/*
 * p5_kill.c - day-1 probe D5, added on 2026-11-30 after the first D1 run
 * hung the guest: when does a process of spinning SCHED_FIFO threads die?
 *
 * Each case forks a victim, sends it a signal, and waits up to 3 s for it
 * to be gone. A case that is still alive is then given SCHED_RR on every
 * thread and waited on for 3 s more. Every spinner here is either below
 * priority 10 or pinned to CPU 1, so CPU 0 stays free and the guest stays
 * reachable whatever happens. The one arrangement that took the whole guest
 * down (unpinned FIFO 10 spinners on every CPU) is not repeated here; it is
 * recorded in evidence/day1/kill_hang_pidin.txt.
 *
 *   main=spin   the victim's main thread is one of the spinners
 *   main=wait   the main thread sits in pause() one priority above them
 *
 * INFO lines only: this probe reports what QNX does and has no pass rule.
 * It is not part of run_probes.sh. Victims that survive are left at RR 5;
 * restart the guest after a run that reports one.
 *
 * QNX 8.0 APIs: fork, kill, waitpid, pthread_create, SchedSet,
 * ThreadCtl(_NTO_TCTL_RUNMASK), devctl(DCMD_PROC_TIDSTATUS).
 */
#include "probe.h"

#include <signal.h>
#include <sys/wait.h>

typedef struct {
    int nspin;      /* spinning threads */
    int pin;        /* CPU to pin the spinners to, or -1 */
    int rr;         /* 1: SCHED_RR spinners */
    int prio;
    int main_waits; /* 1: main thread in pause(), 0: main thread spins too */
    int sig;
} kcase_t;

static kcase_t g_case;

static void *spin_thread(void *arg)
{
    (void)arg;
    if (g_case.pin >= 0)
        probe_pin_self(g_case.pin);
    probe_sched_self(g_case.rr ? SCHED_RR : SCHED_FIFO, g_case.prio);
    for (;;) {
    }
    return NULL;
}

static int count_threads(pid_t pid)
{
    int fd = probe_proc_open(pid);
    if (fd == -1)
        return -1;
    int n = probe_threads(fd, NULL, NULL);
    close(fd);
    return n;
}

static void all_rr(pid_t pid)
{
    int fd = probe_proc_open(pid);
    if (fd == -1)
        return;
    procfs_status st;
    for (pthread_t tid = 1;; tid = st.tid + 1) {
        memset(&st, 0, sizeof st);
        st.tid = tid;
        if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL) != EOK)
            break;
        struct sched_param sp;
        memset(&sp, 0, sizeof sp);
        sp.sched_priority = 5;
        SchedSet(pid, (int)st.tid, SCHED_RR, &sp);
    }
    close(fd);
}

static int wait_gone(pid_t pid, int ms)
{
    for (int i = 0; i < ms / 10; i++) {
        if (waitpid(pid, NULL, WNOHANG) == pid)
            return i * 10;
        usleep(10 * 1000);
    }
    return -1;
}

static void run_case(const kcase_t *k)
{
    g_case = *k;
    pid_t pid = fork();
    if (pid == -1)
        probe_die("fork");
    if (pid == 0) {
        int own = k->main_waits ? k->nspin : k->nspin - 1;
        probe_sched_self(SCHED_FIFO, k->prio + (k->main_waits ? 1 : 0));
        for (int i = 0; i < own; i++) {
            pthread_t t;
            pthread_create(&t, NULL, spin_thread, NULL);
        }
        if (!k->main_waits)
            spin_thread(NULL);
        for (;;)
            pause();
    }
    usleep(200 * 1000);
    int before = count_threads(pid);
    kill(pid, k->sig);
    int ms = wait_gone(pid, 3000);
    char what[160];
    snprintf(what, sizeof what, "spinners=%d pin=%d policy=%s prio=%d main=%s signal=%d threads=%d",
             k->nspin, k->pin, k->rr ? "RR" : "FIFO", k->prio, k->main_waits ? "wait" : "spin",
             k->sig, before);
    if (ms >= 0) {
        probe_result("D5", "kill", "INFO", "%s result=dead after_ms=%d", what, ms);
        return;
    }
    int left = count_threads(pid);
    all_rr(pid);
    ms = wait_gone(pid, 3000);
    if (ms >= 0)
        probe_result("D5", "kill", "INFO",
                     "%s result=alive_after_3s threads_left=%d then_rr=dead after_ms=%d", what,
                     left, ms);
    else
        probe_result("D5", "kill", "INFO",
                     "%s result=alive_after_3s threads_left=%d then_rr=still_alive", what, left);
}

int main(void)
{
    probe_pin_self(0);
    probe_sched_self(SCHED_FIFO, 50);
    static const kcase_t cases[] = {
        /* nspin pin rr prio main_waits sig */
        { 1, 1, 0, 9, 0, SIGKILL },  /* one spinner, which is the main thread */
        { 2, -1, 0, 9, 0, SIGKILL }, /* as many spinners as CPUs */
        { 4, -1, 1, 9, 0, SIGKILL }, /* round robin: every thread gets the CPU */
        { 4, 1, 0, 30, 1, SIGKILL }, /* the hog's shape: main waits, spinners on CPU 1 */
        { 4, 1, 0, 30, 1, SIGALRM }, /* the hog's own 60 s kill */
        { 4, 1, 0, 30, 0, SIGKILL }, /* main thread behind a spinner of its own priority */
        { 4, -1, 0, 9, 0, SIGKILL }, /* the same, unpinned */
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++)
        run_case(&cases[i]);
    return 0;
}
