/*
 * p14_tracectl.c - probe D14: small controls for the kernel event trace, for
 * shell scripts (scripts/qnx/trace_*.sh).
 *
 *   p14_tracectl noclock      delete the CLOCK_TIME kernel call events, which
 *                             every spinning thread makes twice per
 *                             clock_gettime and which would fill the ring
 *   p14_tracectl mark TEXT    insert a user event (class USREVENT, code 1000)
 *   p14_tracectl stop         stop the trace; tracelogger in ring mode then
 *                             writes the ring to its file and exits
 *
 * QNX 8.0 APIs: TraceEvent, ThreadCtl(_NTO_TCTL_IO).
 */
#include <stdio.h>
#include <string.h>
#include <sys/kercalls.h>
#include <sys/neutrino.h>
#include <sys/trace.h>

int main(int argc, char **argv)
{
    if (argc < 2) {
        fputs("usage: p14_tracectl noclock | mark TEXT | stop\n", stderr);
        return 2;
    }
    ThreadCtl(_NTO_TCTL_IO, 0);
    if (strcmp(argv[1], "noclock") == 0) {
        TraceEvent(_NTO_TRACE_DELEVENT, _NTO_TRACE_KERCALLENTER, __KER_CLOCK_TIME);
        TraceEvent(_NTO_TRACE_DELEVENT, _NTO_TRACE_KERCALLEXIT, __KER_CLOCK_TIME);
    } else if (strcmp(argv[1], "mark") == 0 && argc > 2) {
        TraceEvent(_NTO_TRACE_INSERTUSRSTREVENT, 1000, argv[2]);
    } else if (strcmp(argv[1], "stop") == 0) {
        TraceEvent(_NTO_TRACE_STOP);
    } else {
        fputs("usage: p14_tracectl noclock | mark TEXT | stop\n", stderr);
        return 2;
    }
    return 0;
}
