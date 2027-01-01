# Team 5 - Producer-Consumer
EC4SR01 (EC451), Operating Systems, Fall 2026

## Build on Linux

    gcc -std=c11 -Wall -Wextra -O2 produce.c consumer.c -o produce -lrt

Or run `make`. The original Consumer is compiled unchanged.

    ./produce 20 3

N is the number of random integers; B is the number of messages the queue
can hold. Both must be positive integers. B must not exceed the configured
Linux message queue limit (`cat /proc/sys/fs/mqueue/msg_max`, often 10).

## Program structure

- produce.c: input checking, queue creation, fork(), rand(), mq_send(),
  timestamp collection and waitpid().
- consumer.c: Mawada's original file, kept byte-for-byte unchanged.
  It receives, prints and flushes N integers and closes its queue descriptor.
  The child in produce.c calls this function and measures t2 on its return.
- consumer.h: shared function declaration.
- experiments.py: run all 25 required cases with at least 30 repetitions,
  check the output and store the observations.

The parent creates a blocking POSIX queue with B messages of sizeof(int)
and forks the consumer. All random integers use mq_send/mq_receive with
equal priority. The pipe is only for returning t2 to the parent. There
is no shared memory. The queue name is unlinked after opening it and
the descriptors are closed after use.

## Timing (milliseconds)

t0 immediately before fork(); t1 before generating the first integer;
t2 immediately after consumer() returns, once the final integer has been
printed and flushed. Mawada's original function closes its queue descriptor
before returning, so that final mq_close() and the function return are
included in the measured interval. No changes to consumer.c are needed.
Initialization = t1 - t0. Transmission = t2 - t1. Queue setup and the
final waitpid() are outside the two measured intervals.

## Experiments

    python3 experiments.py 30 results

Choose a new output directory each time (e.g. results_lab). Python 3
uses a pseudo-terminal to capture and show the ordinary program output.
There are 25 cases and 30 runs per case: 750 total. Each run is checked
for a successful exit, exactly N integer lines and two timing lines.

Outputs: raw_times.csv, summary.csv, histogram_320_10.csv,
terminal_output.log, run_info.json. Sample standard deviation uses n-1.

The supplied dataset was measured on Debian 13 in a separate verification
environment, because Alcatel-Lab was unavailable. Obtain the instructor's
approval for the alternative or rerun the final executable on Alcatel-Lab.
The supplied tables and histogram refer to the included dataset only.

## Team coordination

Repository: https://github.com/Mawada57/Team5-ProducerConsumer

Use individual branches, descriptive commits and review the merged program
before submission. The integrated revision in this ZIP has not been
pushed to the shared repository. Each member should verify and commit
their own contribution and understand the complete program for the demo.
