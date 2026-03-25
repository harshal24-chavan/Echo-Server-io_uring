## Goal: Learn IO_URING -> liburing library.
### IO_URING:
- **struct io_uring ring**: Core of the whole library. has both Submission Queue and Completion Queue.
- **Submission Queue Entries (SQEs):** like a receipt we hand over to kernel saying "Please do this operation"
- **Completion Queue Entries (CQEs):** Kernel says "I finished this I/O operation, here's the result"
- **Async operations:** io_uring is by default asynchronous -> so we need to keep track of what receipt we send into SQEs inorder to deliver it to correct client after getting it from CQEs.
    - **RequestData:** we make a data structure using struct which handles the io_uring operations states (Event Types -> accept, read, write), client information ->(file descriptors, address, address_length, message_buffer).

  ### To run the echo server:
  ```bash
  g++ main.cpp -o echo_server -luring && ./echo_server
  ```
  ### To test the echo server: (we'll use Netcat)
  ```bash
  nc localhost 8080
  ```
