#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/time.h>

/* Máximo de tareas soportadas */
#define MAX_TASKS 64

/* Descriptor de una tarea leída del archivo de configuración */
typedef struct {
    int                casio_id;
    int                num_jobs;
    long               duration_ms;
    unsigned long long deadline_ns;
    pid_t              pid;         /* PID del proceso hijo */
} task_descriptor_t;

static task_descriptor_t tasks[MAX_TASKS];
static int  total_tasks    = 0;
static int  tasks_finished = 0;

/*
 * sigusr1_handler - SIGUSR1 indica que todas las tareas arrancaron.
 * casio_task envía SIGUSR1 al padre cuando ya configuró SCHED_CASIO.
 */
static void sigusr1_handler(int signum){
    printf("I will send a SIGUSR1 signal to start all tasks\n");
}

/*
 * sigusr2_handler - SIGUSR2 indica que una tarea terminó.
 * Al completarse todas, imprime el mensaje final.
 */
static void sigusr2_handler(int signum){
    tasks_finished++;
    if (tasks_finished >= total_tasks){
        printf("I will send a SIGUSR2 signal to finish all tasks\n");
        printf("All tasks have finished properly!!!\n");
    }
}

/*
 * parse_system_file - Lee el archivo de configuración.
 * Retorna el número de tareas leídas, -1 en error.
 */
static int parse_system_file(const char* filename){
    FILE* f = fopen(filename, "r");
    if (!f){
        perror("fopen");
        return -1;
    }

    if (fscanf(f, "%d", &total_tasks) != 1 || total_tasks > MAX_TASKS){
        fprintf(stderr, "Error leyendo número de tareas\n");
        fclose(f);
        return -1;
    }

    for (int i = 0; i < total_tasks; i++){
        fscanf(f, "%d %d %ld %llu",
               &tasks[i].casio_id,
               &tasks[i].num_jobs,
               &tasks[i].duration_ms,
               &tasks[i].deadline_ns);
        tasks[i].pid = -1;
    }

    fclose(f);
    return total_tasks;
}

/*
 * launch_tasks - Crea un proceso hijo por cada tarea definida en el archivo.
 * Cada hijo ejecuta casio_task con sus parámetros correspondientes.
 */
static void launch_tasks(void){
    for (int i = 0; i < total_tasks; i++){
        pid_t pid = fork();
        if (pid == 0){
            /* Proceso hijo: construye los argumentos y ejecuta casio_task */
            char id_str[16], jobs_str[16], dur_str[16], dl_str[32];
            snprintf(id_str,   sizeof(id_str),   "%d",   tasks[i].casio_id);
            snprintf(jobs_str, sizeof(jobs_str),  "%d",   tasks[i].num_jobs);
            snprintf(dur_str,  sizeof(dur_str),   "%ld",  tasks[i].duration_ms);
            snprintf(dl_str,   sizeof(dl_str),    "%llu", tasks[i].deadline_ns);

            execl("./casio_task", "casio_task",
                  id_str, jobs_str, dur_str, dl_str, NULL);

            /* execl solo retorna en caso de error */
            perror("execl");
            exit(EXIT_FAILURE);
        } else if (pid > 0){
            tasks[i].pid = pid;
        } else {
            perror("fork");
        }
    }
}

/*
 * wait_for_all - Espera a que todos los procesos hijo terminen.
 */
static void wait_for_all(void){
    for (int i = 0; i < total_tasks; i++){
        if (tasks[i].pid > 0)
            waitpid(tasks[i].pid, NULL, 0);
    }
}

int main(int argc, char* argv[]){
    if (argc < 2){
        fprintf(stderr, "Usage: %s <system_file>\n", argv[0]);
        return EXIT_FAILURE;
    }

    /* Registrar manejadores antes de lanzar tareas */
    signal(SIGUSR1, sigusr1_handler);
    signal(SIGUSR2, sigusr2_handler);

    if (parse_system_file(argv[1]) < 0)
        return EXIT_FAILURE;

    launch_tasks();
    wait_for_all();

    return EXIT_SUCCESS;
}
