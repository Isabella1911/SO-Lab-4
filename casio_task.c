#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/time.h>   /* itimerval, setitimer */
#include <sched.h>      /* sched_setscheduler, SCHED_CASIO */

/* Parámetros globales accesibles desde el signal handler */
static int  g_casio_id;
static int  g_num_jobs;
static int  g_current_job = 0;
static long g_job_duration_ms;

/*
 * job_done_handler - Se invoca al expirar el timer (SIGALRM).
 * Cada expiración representa un job completado. Al terminar todos, sale.
 */
static void job_done_handler(int signum){
    g_current_job++;

    printf("Job(%d,%d) ends (%.6f)\n",
           g_casio_id, g_current_job,
           (double)g_job_duration_ms / 1000.0);

    if (g_current_job >= g_num_jobs){
        printf("Task(%d) has finished\n", g_casio_id);
        exit(EXIT_SUCCESS);
    }

    printf("Job(%d,%d) starts\n", g_casio_id, g_current_job + 1);
}

/*
 * configure_casio_policy - Cambia la política del proceso a SCHED_CASIO.
 * Muestra la prioridad antes y después del cambio para verificar el efecto.
 */
static void configure_casio_policy(unsigned int casio_id, unsigned long long deadline){
    struct sched_param param;
    memset(&param, 0, sizeof(param));

    param.sched_priority = 0;   /* EDF no usa prioridad estática */
    param.casio_id       = casio_id;
    param.deadline       = deadline;

    printf("Before sched_setscheduler:priority %d\n", param.sched_priority);

    if (sched_setscheduler(0, SCHED_CASIO, &param) != 0){
        perror("ERROR: Invalid argument");
    }

    printf("After sched_setscheduler:priority %d\n", param.sched_priority);
}

/*
 * arm_timer - Configura un timer POSIX que dispara SIGALRM cada
 * itimerval.it_value    = delay inicial
 * itimerval.it_interval = repetición periódica
 */
static void arm_timer(long duration_ms){
    struct itimerval timer;
    timer.it_value.tv_sec      = duration_ms / 1000;
    timer.it_value.tv_usec     = (duration_ms % 1000) * 1000;
    timer.it_interval.tv_sec   = duration_ms / 1000;
    timer.it_interval.tv_usec  = (duration_ms % 1000) * 1000;
    setitimer(ITIMER_REAL, &timer, NULL);
}

/*
 * main - Punto de entrada de la tarea.
 * Argumentos: casio_id  num_jobs  job_duration_ms  deadline_ns
 */
int main(int argc, char* argv[]){
    unsigned long long deadline;

    if (argc < 5){
        fprintf(stderr, "Usage: %s casio_id num_jobs duration_ms deadline_ns\n", argv[0]);
        return EXIT_FAILURE;
    }

    g_casio_id       = atoi(argv[1]);
    g_num_jobs       = atoi(argv[2]);
    g_job_duration_ms= atol(argv[3]);
    deadline         = (unsigned long long)atoll(argv[4]);

    printf("pid[%d]\n", getpid());
    printf("deadline[%llu]\n", deadline);

    /* Registrar manejador de señal antes de configurar el timer */
    signal(SIGALRM, job_done_handler);

    configure_casio_policy(g_casio_id, deadline);

    printf("Task(%d) has just started\n", g_casio_id);
    printf("Job(%d,1) starts\n", g_casio_id);

    arm_timer(g_job_duration_ms);

    /* Espera activa mediante pause(); el control real lo lleva SIGALRM */
    while(1){
        pause();
    }

    return EXIT_SUCCESS;
}
