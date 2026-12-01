/*
 * qnx_shim: sys/trace.h. TraceEvent per the QNX 8.0 lib_ref page TraceEvent
 * (a varargs call), with the control and event class constants probes D12 and
 * D14 use. Values are placeholders.
 */
#ifndef QNX_SHIM_SYS_TRACE_H
#define QNX_SHIM_SYS_TRACE_H

#define _NTO_TRACE_STOP 1
#define _NTO_TRACE_DELEVENT 2
#define _NTO_TRACE_INSERTUSRSTREVENT 3
#define _NTO_TRACE_KERCALLENTER 4
#define _NTO_TRACE_KERCALLEXIT 5

int TraceEvent(int cmd, ...);

#endif
