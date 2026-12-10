# bench-queue

Jobs for the owner's machines.  One file a job in `queue/`, run once each by
`utils/bench_queue.sh` (see the development branch).  The report of a job is
uploaded to the `bench-results` branch.  Nothing else lives here.

    job=pi_hello                 utils/<job>.sh on the development branch
    host=pi                      a name in ~/.config/mercury-bench/hosts (default pi)
    ref=<40 hex digits>          commit to take the script from (optional)
    args=FULL=1                  environment for the job (optional)
