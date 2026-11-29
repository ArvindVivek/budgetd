/* qnx_shim: pthread.h subset (pthread_create.html, pthread_setschedparam.html, ...). */
#ifndef QNX_SHIM_PTHREAD_H
#define QNX_SHIM_PTHREAD_H

#include <sched.h>
#include <sys/types.h>
#include <time.h>

typedef struct {
    int __flags;
    size_t __stacksize;
    void *__stackaddr;
    int __policy;
    struct sched_param __param;
} pthread_attr_t;

typedef struct {
    int __count;
    unsigned __owner;
} pthread_mutex_t;

typedef struct {
    int __flags;
} pthread_mutexattr_t;

#define PTHREAD_INHERIT_SCHED 0
#define PTHREAD_EXPLICIT_SCHED 2
#define PTHREAD_PRIO_INHERIT 1

int pthread_create(pthread_t *t, const pthread_attr_t *attr, void *(*fn)(void *), void *arg);
pthread_t pthread_self(void);
int pthread_join(pthread_t t, void **ret);
int pthread_detach(pthread_t t);
int pthread_attr_init(pthread_attr_t *attr);
int pthread_attr_destroy(pthread_attr_t *attr);
int pthread_attr_setinheritsched(pthread_attr_t *attr, int inherit);
int pthread_attr_setschedpolicy(pthread_attr_t *attr, int policy);
int pthread_attr_setschedparam(pthread_attr_t *attr, const struct sched_param *param);
int pthread_setschedparam(pthread_t t, int policy, const struct sched_param *param);
int pthread_getschedparam(pthread_t t, int *policy, struct sched_param *param);
int pthread_getcpuclockid(pthread_t t, clockid_t *clock_id);
int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *attr);
int pthread_mutex_lock(pthread_mutex_t *m);
int pthread_mutex_unlock(pthread_mutex_t *m);

#endif
