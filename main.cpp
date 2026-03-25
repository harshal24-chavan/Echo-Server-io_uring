#include <chrono>
#include <cstring>
#include <iostream>
#include <liburing.h>
#include <liburing/io_uring.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

#define PORT 8080
#define QUEUE_DEPTH 256 // How many requests the rings can hold
#define MAX_MSG_SIZE 512

enum EventType { ACCEPT, READ, WRITE };

struct RequestData {
  EventType type;
  int client_fd;
  char buffer[MAX_MSG_SIZE];
  sockaddr_in client_addr;
  socklen_t client_addr_len;
};

void add_accept_request(struct io_uring *ring, int server_fd) {
  // to accept requests we'll need the SQE
  struct io_uring_sqe *sqe = io_uring_get_sqe(ring);

  // create the Request we have to feed into SQE
  RequestData *req = new RequestData();
  req->type = ACCEPT;
  req->client_addr_len = sizeof(req->client_addr);

  // Fill out the ticket: "Kernel, please accept a connection on server_fd"
  io_uring_prep_accept(sqe, server_fd, (struct sockaddr *)&req->client_addr,
                       &req->client_addr_len, 0);

  // putting the Request into our SQE
  io_uring_sqe_set_data(sqe, req);
}

void add_read_request(struct io_uring *ring, int client_fd) {
  struct io_uring_sqe *sqe = io_uring_get_sqe(ring);

  RequestData *req = new RequestData();
  req->type = READ;
  req->client_fd = client_fd;

  io_uring_prep_recv(sqe, client_fd, req->buffer, MAX_MSG_SIZE, 0);
  io_uring_sqe_set_data(sqe, req);
}

void add_write_request(struct io_uring *ring, int client_fd, char *data,
                       int length) {
  struct io_uring_sqe *sqe = io_uring_get_sqe(ring);

  RequestData *req = new RequestData();
  req->type = WRITE;
  req->client_fd = client_fd;

  memcpy(req->buffer, data, length); // copy data into buffer

  io_uring_prep_send(sqe, client_fd, req->buffer, length, 0);
  io_uring_sqe_set_data(sqe, req);
}

int main() {
  std::cout << "Getting (socket) server file descriptor" << std::endl;
  int server_fd = socket(AF_INET, SOCK_STREAM, 0);
  int opt = 1;
  setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  std::cout << "socket address setup" << std::endl;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = INADDR_ANY;
  address.sin_port = htons(PORT);

  std::cout << "binding to the socket." << std::endl;
  bind(server_fd, (struct sockaddr *)&address, sizeof(address));
  listen(server_fd, 256);

  // io_uring initialization
  std::cout << "Initializing IO_URING Queue" << std::endl;
  struct io_uring ring;
  io_uring_queue_init(QUEUE_DEPTH, &ring, 0);

  std::cout << "io_uring Echo Server listening on port " << PORT << "...\n";

  // kickstarting the server
  add_accept_request(&ring, server_fd);

  // flush to kernel: "telling kernel that I have added something to SQE"
  io_uring_submit(&ring);

  while (true) {
    struct io_uring_cqe *cqe;

    // std::this_thread::sleep_for(std::chrono::seconds(2));

    // waiting for Completion Queue Entry
    io_uring_wait_cqe(&ring, &cqe);

    RequestData *req = (RequestData *)io_uring_cqe_get_data(cqe);

    int result = cqe->res;

    if (result < 0) {
      std::cerr << "Async operation failed: " << strerror(-result) << "\n";
      close(req->client_fd);
      delete req;
    } else {
      if (req->type == ACCEPT) {
        int new_client_fd = result;

        // we got a client now read from it
        add_read_request(&ring, new_client_fd);

        // to keep on listening we need to send another read request else it
        // will stop
        add_accept_request(&ring, server_fd);
      } else if (req->type == READ) {

        int bytes_read = result;
        if (bytes_read == 0) {
          close(req->client_fd);
        } else {
          // we have read from it, now write into the buffer
          add_write_request(&ring, req->client_fd, req->buffer, bytes_read);
        }
      } else if (req->type == WRITE) {
        // we now read from this client, asking the kernel to again be ready to
        // read from this client
        add_read_request(&ring, req->client_fd);
      }
      // cleaning up the memory
      delete req;
    }

    // Mark this receipt as "seen" so the kernel can reuse the space in the ring
    io_uring_cqe_seen(&ring, cqe);
    // Ring the doorbell again to submit any new requests we just queued up
    io_uring_submit(&ring);
  }

  io_uring_queue_exit(&ring);
  close(server_fd);

  return 0;
}
