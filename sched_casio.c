struct casio_event_log casio_event_log;

/* Devuelve un puntero a la bitácora global. */
struct casio_event_log* get_casio_event_log(){
    return &casio_event_log;
}

/*
 * register_casio_event - Almacena un evento en la bitácora.
 * @t: timestamp obtenido con sched_clock()
 * @m: mensaje descriptivo del evento
 */
void register_casio_event(unsigned long long t, char* m, int a){
    if (casio_event_log.lines < CASIO_MAX_EVENT_LINES){
        casio_event_log.casio_event[casio_event_log.lines].action    = a;
        casio_event_log.casio_event[casio_event_log.lines].timestamp = t;
        /* strncpy garantiza que no se desborde el buffer del mensaje */
        strncpy(casio_event_log.casio_event[casio_event_log.lines].msg,
                m, CASIO_MSG_SIZE - 1);
        casio_event_log.lines++;
    } else {
        printk(KERN_ALERT "register_casio_event: full\n");
    }
}

/*
 * init_casio_event_log - Inicializa la bitácora y registra el primer evento.
 * Se invoca desde sched_init() al arrancar el kernel.
 */
void init_casio_event_log(){
    char msg[CASIO_MSG_SIZE];
    casio_event_log.lines  = casio_event_log.cursor = 0;
    snprintf(msg, CASIO_MSG_SIZE, "init_casio_event_log: (%lu:%lu)",
             casio_event_log.lines, casio_event_log.cursor);
    register_casio_event(sched_clock(), msg, CASIO_MSG);
}

/*
 * init_casio_rq - Prepara una casio_rq vacía para su uso.
 * @casio_rq: puntero a la estructura a inicializar (una por CPU).
 */
void init_casio_rq(struct casio_rq* casio_rq){
    casio_rq->casio_rb_root = RB_ROOT;
    INIT_LIST_HEAD(&casio_rq->casio_list_head);
    atomic_set(&casio_rq->nr_running, 0);
}

/*
 * add_casio_task_2_list - Crea e inserta una casio_task en la lista.
 * @rq: ready queue del CPU actual
 * @p : task_struct del proceso que acaba de cambiar a política CASIO
 */
void add_casio_task_2_list(struct casio_rq* rq, struct task_struct* p){
    struct list_head*  ptr       = NULL;
    struct casio_task* new       = NULL;
    struct casio_task* casio_task = NULL;
    char msg[CASIO_MSG_SIZE];   /* buffer para el evento de log */

    if (rq && p){
        new = (struct casio_task*)kzalloc(sizeof(struct casio_task), GFP_KERNEL);
        if (new){
            casio_task          = NULL;
            new->task           = p;
            new->absolute_deadline = 0;  /* se calculará en enqueue */

            /*
             * Recorre la lista buscando el primer nodo cuyo casio_id
             * sea mayor; inserta antes de él para mantener el orden.
             */
            list_for_each(ptr, &rq->casio_list_head){
                casio_task = list_entry(ptr, struct casio_task, casio_list_node);
                if (casio_task){
                    if (new->task->casio_id < casio_task->task->casio_id){
                        list_add(&new->casio_list_node, ptr);
                        /* Registro del evento de adición */
                        snprintf(msg, CASIO_MSG_SIZE,
                                 "add_casio_task_2_list: %d:%d:%llu",
                                 new->task->casio_id,
                                 new->task->pid,
                                 new->absolute_deadline);
                        register_casio_event(sched_clock(), msg, CASIO_MSG);
                        return;
                    }
                }
            }
            /* Si no encontró un nodo mayor, inserta al final */
            list_add(&new->casio_list_node, &rq->casio_list_head);
            snprintf(msg, CASIO_MSG_SIZE,
                     "add_casio_task_2_list: %d:%d:%llu",
                     new->task->casio_id,
                     new->task->pid,
                     new->absolute_deadline);
            register_casio_event(sched_clock(), msg, CASIO_MSG);
        } else {
            printk(KERN_ALERT "add_casio_task_2_list: kzalloc\n");
        }
    } else {
        printk(KERN_ALERT "add_casio_task_2_list: null pointers\n");
    }
}

/*
 * rem_casio_task_list - Elimina y libera la casio_task asociada a p.
 * @rq: ready queue del CPU actual
 * @p : task_struct del proceso a eliminar
 */
void rem_casio_task_list(struct casio_rq* rq, struct task_struct* p){
    struct list_head*  ptr       = NULL;
    struct list_head*  next      = NULL;
    struct casio_task* casio_task = NULL;
    char msg[CASIO_MSG_SIZE];

    if (rq && p){
        list_for_each_safe(ptr, next, &rq->casio_list_head){
            casio_task = list_entry(ptr, struct casio_task, casio_list_node);
            if (casio_task){
                if (casio_task->task->casio_id == p->casio_id){
                    list_del(ptr);
                    snprintf(msg, CASIO_MSG_SIZE,
                             "rem_casio_task_list: %d:%d:%llu",
                             casio_task->task->casio_id,
                             casio_task->task->pid,
                             casio_task->absolute_deadline);
                    register_casio_event(sched_clock(), msg, CASIO_MSG);
                    kfree(casio_task);
                    return;
                }
            }
        }
    }
}

/*
 * find_casio_task_list - Busca la casio_task de p en la lista.
 * @rq: ready queue del CPU actual
 * @p : task_struct a buscar
 */
struct casio_task* find_casio_task_list(struct casio_rq* rq, struct task_struct* p){
    struct list_head*  ptr       = NULL;
    struct casio_task* casio_task = NULL;

    if (rq && p){
        list_for_each(ptr, &rq->casio_list_head){
            casio_task = list_entry(ptr, struct casio_task, casio_list_node);
            if (casio_task){
                if (casio_task->task->casio_id == p->casio_id){
                    return casio_task;
                }
            }
        }
    }
    return NULL;
}
/*
 * insert_casio_task_rb_tree - Inserta p en el árbol ordenado por deadline.
 * Los nodos con deadline menor quedan a la izquierda (subárbol izquierdo
 * contiene deadlines más urgentes).
 */
void insert_casio_task_rb_tree(struct casio_rq* rq, struct casio_task* p){
    struct rb_node**   node   = NULL;
    struct rb_node*    parent = NULL;
    struct casio_task* entry  = NULL;

    node = &rq->casio_rb_root.rb_node;

    while (*node != NULL){
        parent = *node;
        entry  = rb_entry(parent, struct casio_task, casio_rb_node);
        if (entry){
            if (p->absolute_deadline < entry->absolute_deadline){
                node = &parent->rb_left;   /* deadline más urgente → izquierda */
            } else {
                node = &parent->rb_right;
            }
        }
    }
    /* Enlaza el nuevo nodo con su padre y reequilibra el árbol */
    rb_link_node(&p->casio_rb_node, parent, node);
    rb_insert_color(&p->casio_rb_node, &rq->casio_rb_root);
}

/*
 * remove_casio_task_rb_tree - Extrae p del árbol y nulifica sus punteros.
 */
void remove_casio_task_rb_tree(struct casio_rq* rq, struct casio_task* p){
    rb_erase(&(p->casio_rb_node), &(rq->casio_rb_root));
    p->casio_rb_node.rb_left = p->casio_rb_node.rb_right = NULL;
}

/*
 * earliest_deadline_casio_task_rb_tree - Retorna la tarea con el deadline
 * Retorna NULL si el árbol está vacío.
 */
struct casio_task* earliest_deadline_casio_task_rb_tree(struct casio_rq* rq){
    struct rb_node*    node = NULL;
    struct casio_task* p    = NULL;

    node = rq->casio_rb_root.rb_node;
    if (node == NULL)
        return NULL;

    /* Desciende siempre por la izquierda hasta el mínimo */
    while (node->rb_left != NULL){
        node = node->rb_left;
    }
    p = rb_entry(node, struct casio_task, casio_rb_node);
    return p;
}
/*
 * enqueue_task_casio - Pone una tarea en la ready queue del árbol.
 * @rq    : run queue del CPU
 * @p     : proceso que pasa a estado "listo"
 * @wakeup: indica si viene de un wakeup (no usado aquí)g.
 */
static void enqueue_task_casio(struct rq* rq, struct task_struct* p, int wakeup){
    struct casio_task* t = NULL;
    char msg[CASIO_MSG_SIZE];

    if (p){
        t = find_casio_task_list(&rq->casio_rq, p);
        if (t){
            /* Deadline absoluto = tiempo actual + periodo/deadline relativo */
            t->absolute_deadline = sched_clock() + p->deadline;
            insert_casio_task_rb_tree(&rq->casio_rq, t);
            atomic_inc(&rq->casio_rq.nr_running);
            snprintf(msg, CASIO_MSG_SIZE, "(%d:%d:%llu)",
                     p->casio_id, p->pid, t->absolute_deadline);
            register_casio_event(sched_clock(), msg, CASIO_ENQUEUE);
        } else {
            printk(KERN_ALERT "enqueue_task_casio\n");
        }
    }
}

/*
 * dequeue_task_casio - Retira una tarea de la ready queue del árbol.
 * @rq   : run queue del CPU
 * @p    : proceso que deja de estar listo (duerme o termina)
 * @sleep: indica si el proceso va a dormir
 */
static void dequeue_task_casio(struct rq* rq, struct task_struct* p, int sleep){
    struct casio_task* t = NULL;
    char msg[CASIO_MSG_SIZE];

    if (p){
        t = find_casio_task_list(&rq->casio_rq, p);
        if (t){
            snprintf(msg, CASIO_MSG_SIZE, "(%d:%d:%llu)",
                     t->task->casio_id, t->task->pid, t->absolute_deadline);
            register_casio_event(sched_clock(), msg, CASIO_DEQUEUE);
            remove_casio_task_rb_tree(&rq->casio_rq, t);
            atomic_dec(&rq->casio_rq.nr_running);
            /* Si el proceso murió, borrarlo también de la lista maestra */
            if (t->task->state == TASK_DEAD   ||
                t->task->state == EXIT_DEAD    ||
                t->task->state == EXIT_ZOMBIE){
                rem_casio_task_list(&rq->casio_rq, t->task);
            }
        } else {
            printk(KERN_ALERT "dequeue_task_casio\n");
        }
    }
}

/*
 * check_preempt_curr_casio - Decide si la tarea en CPU debe ser preemptada.
 * @rq: run queue del CPU
 * @p : tarea recién puesta en estado listo (candidata a preemptar)
 */
static void check_preempt_curr_casio(struct rq* rq, struct task_struct* p){
    struct casio_task* t    = NULL;
    struct casio_task* curr = NULL;

    if (rq->curr->policy != SCHED_CASIO){
        /* La tarea actual no es CASIO: CASIO tiene mayor prioridad, preempta */
        resched_task(rq->curr);
    } else {
        t = earliest_deadline_casio_task_rb_tree(&rq->casio_rq);
        if (t){
            curr = find_casio_task_list(&rq->casio_rq, rq->curr);
            if (curr){
                /* Preemptar solo si hay un deadline más urgente en la cola */
                if (t->absolute_deadline < curr->absolute_deadline)
                    resched_task(rq->curr);
            } else {
                printk(KERN_ALERT "check_preempt_curr_casio\n");
            }
        }
    }
}

/*
 * pick_next_task_casio - Elige la siguiente tarea a ejecutar.
 * Retorna la tarea con el deadline más próximo del árbol, o NULL si no hay.
 */
static struct task_struct* pick_next_task_casio(struct rq* rq){
    struct casio_task* t = NULL;
    t = earliest_deadline_casio_task_rb_tree(&rq->casio_rq);
    if (t){
        return t->task;
    }
    return NULL;
}

/*
 * put_prev_task_casio - Notifica que la tarea actual deja el CPU.
 * En esta implementación básica no se requiere acción adicional; en una
 * implementación completa de EDF con CBS se recalcularía el presupuesto.
 */
static void put_prev_task_casio(struct rq* rq, struct task_struct* prev){
    /* No se necesita acción para esta implementación */
}

/* =========================================================================
 * Soporte para SMP (multiprocesador)
 * =========================================================================
 * Las funciones de balanceo de carga devuelven 0/falso, indicando que esta
 * implementación no migra tareas CASIO entre CPUs.  En un sistema real se
 * implementaría la lógica de migración respetando los deadlines.
 */
#ifdef CONFIG_SMP
static unsigned long load_balance_casio(struct rq* this_rq, int this_cpu,
                                         struct rq* busiest,
                                         unsigned long max_load_move,
                                         struct sched_domain* sd,
                                         enum cpu_idle_type idle,
                                         int* all_pinned, int* this_best_prio){
    return 0;   /* Sin migración de tareas CASIO entre CPUs */
}

static int move_one_task_casio(struct rq* this_rq, int this_cpu,
                                struct rq* busiest,
                                struct sched_domain* sd,
                                enum cpu_idle_type idle){
    return 0;   /* Sin migración de tareas CASIO entre CPUs */
}
#endif

/*
 * set_curr_task_casio - Llamada cuando una tarea CASIO se convierte en
 * la tarea actual del CPU.  Sin acción en esta implementación básica.
 */
static void set_curr_task_casio(struct rq* rq){
    /* No se necesita acción para esta implementación */
}

/*
 * task_tick_casio - Llamada en cada tick del timer para la tarea actual.
 * En EDF puro las tareas no se expulsan por quantum; solo por deadline.
 * Una implementación con CBS recalcularía el presupuesto aquí.
 */
static void task_tick_casio(struct rq* rq, struct task_struct* p){
    /* No se necesita acción para esta implementación básica de EDF */
}

/* =========================================================================
 * Clase de calendarización CASIO
 * =========================================================================
 * Estructura que actúa como "interfaz" del planificador (similar a una
 * interfaz en Java).  El campo .next = &rt_sched_class establece la cadena
 * de prioridades: si CASIO no tiene tareas listas, el kernel consulta RT;
 * si RT tampoco, consulta CFS.
 *
 * Esta constante DEBE declararse DESPUÉS de todas las funciones que
 * referencia, de lo contrario el compilador de C no encontrará los símbolos.
 */
const struct sched_class casio_sched_class = {
    .next              = &rt_sched_class,      /* fallback: política RT */
    .enqueue_task      = enqueue_task_casio,
    .dequeue_task      = dequeue_task_casio,
    .check_preempt_curr= check_preempt_curr_casio,
    .pick_next_task    = pick_next_task_casio,
    .put_prev_task     = put_prev_task_casio,
#ifdef CONFIG_SMP
    .load_balance      = load_balance_casio,
    .move_one_task     = move_one_task_casio,
#endif
    .set_curr_task     = set_curr_task_casio,
    .task_tick         = task_tick_casio,
};
