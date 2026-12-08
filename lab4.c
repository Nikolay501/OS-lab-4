#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/list.h>
#include <linux/atomic.h>
#include <linux/delay.h>
#include <linux/random.h>
#include <linux/workqueue.h>

#define WQ_NAME        "tsulab_wq"
#define WQ_MAX_ACTIVE  2

#define JOBS_MIN       3
#define JOBS_MAX       5
#define STAGES_MIN     3
#define STAGES_MAX     6
#define STAGE_MS_MIN   1000
#define STAGE_MS_MAX   2000

enum job_state {
    JOB_QUEUED,
    JOB_RUNNING,
    JOB_DONE,
    JOB_ABORTED,
    JOB_CANCELLED,
};

struct lab_job {
    struct work_struct work;
    struct list_head   node;
    unsigned int       id;
    unsigned int       stages;
    unsigned int       stage_ms;
    unsigned int       done;
    enum job_state     state;
};

static struct workqueue_struct *wq;
static LIST_HEAD(jobs);
static atomic_t stopping = ATOMIC_INIT(0);

static unsigned int rand_range(unsigned int lo, unsigned int hi)
{
    u32 r;

    get_random_bytes(&r, sizeof(r));
    return lo + r % (hi - lo + 1);
}

static void lab_job_fn(struct work_struct *w)
{
    struct lab_job *job = container_of(w, struct lab_job, work);
    unsigned int s;

    job->state = JOB_RUNNING;
    pr_info("tsulab: work %u started (%u stages, %u ms each)\n",
            job->id, job->stages, job->stage_ms);

    for (s = 1; s <= job->stages; s++) {
        if (atomic_read(&stopping)) {
            job->state = JOB_ABORTED;
            pr_info("tsulab: work %u aborted before stage %u/%u\n",
                    job->id, s, job->stages);
            return;
        }

        pr_info("tsulab: work %u: stage %u of %u\n",
                job->id, s, job->stages);
        msleep(job->stage_ms);
        job->done = s;
    }

    job->state = JOB_DONE;
    pr_info("tsulab: work %u finished\n", job->id);
}

static void tsulab_shutdown(void)
{
    struct lab_job *job, *tmp;
    unsigned int n_done = 0, n_aborted = 0, n_cancelled = 0;

    atomic_set(&stopping, 1);

    list_for_each_entry(job, &jobs, node) {
        if (cancel_work_sync(&job->work))
            job->state = JOB_CANCELLED;
    }

    if (wq) {
        destroy_workqueue(wq);
        wq = NULL;
    }

    list_for_each_entry_safe(job, tmp, &jobs, node) {
        switch (job->state) {
        case JOB_DONE:
            n_done++;
            pr_info("tsulab: work %u: completed (%u/%u stages)\n",
                    job->id, job->done, job->stages);
            break;
        case JOB_ABORTED:
            n_aborted++;
            pr_info("tsulab: work %u: cancelled while running (%u/%u stages done)\n",
                    job->id, job->done, job->stages);
            break;
        default:
            n_cancelled++;
            pr_info("tsulab: work %u: cancelled before start\n", job->id);
            break;
        }
        list_del(&job->node);
        kfree(job);
    }

    pr_info("tsulab: all works accounted for: %u completed, %u aborted, %u cancelled\n",
            n_done, n_aborted, n_cancelled);
}

static int __init tsulab_init(void)
{
    unsigned int count, i;

    pr_info("Welcome to the Tomsk State University\n");

    wq = alloc_workqueue(WQ_NAME, WQ_UNBOUND, WQ_MAX_ACTIVE);
    if (!wq) {
        pr_err("tsulab: cannot create workqueue\n");
        return -ENOMEM;
    }

    count = rand_range(JOBS_MIN, JOBS_MAX);

    for (i = 1; i <= count; i++) {
        struct lab_job *job = kzalloc(sizeof(*job), GFP_KERNEL);

        if (!job) {
            pr_err("tsulab: out of memory\n");
            tsulab_shutdown();
            return -ENOMEM;
        }

        job->id       = i;
        job->stages   = rand_range(STAGES_MIN, STAGES_MAX);
        job->stage_ms = rand_range(STAGE_MS_MIN, STAGE_MS_MAX);
        job->state    = JOB_QUEUED;
        INIT_WORK(&job->work, lab_job_fn);

        list_add_tail(&job->node, &jobs);
        queue_work(wq, &job->work);
        pr_info("tsulab: work %u queued (%u stages)\n", job->id, job->stages);
    }

    pr_info("tsulab: %u works queued, init returns immediately\n", count);
    return 0;
}

static void __exit tsulab_exit(void)
{
    pr_info("tsulab: unloading, stopping works...\n");
    tsulab_shutdown();
    pr_info("Tomsk State University forever!\n");
}

module_init(tsulab_init);
module_exit(tsulab_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("os/lab4: long-running works via own workqueue");