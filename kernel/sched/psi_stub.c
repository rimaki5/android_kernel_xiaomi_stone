#ifndef CONFIG_PSI

#include <linux/atomic.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/kref.h>
#include <linux/list.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/poll.h>
#include <linux/proc_fs.h>
#include <linux/psi.h>
#include <linux/sched.h>
#include <linux/sched/clock.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/wait.h>

#define WINDOW_MIN_US	500000
#define WINDOW_MAX_US	10000000

#define PSI_MEM_SOME	0
#define PSI_MEM_FULL	1
#define PSI_MEM_STATES	2
#define PSI_AVG_PERIODS	3
#define PSI_STUB_WAKE_BATCH	8

struct psi_stub_trigger {
	int state;
	u64 threshold_ns;
	u64 window_ns;
	u64 last_event_ns;
	u64 win_start_ns;
	u64 win_growth_ns;
	u64 last_total_ns;
	atomic_t event;
	wait_queue_head_t event_wait;
	struct kref refcount;
	struct list_head node;
};

static const u64 avg_window_ns[PSI_AVG_PERIODS] = {
	10ULL * NSEC_PER_SEC,
	60ULL * NSEC_PER_SEC,
	300ULL * NSEC_PER_SEC,
};

static DEFINE_SPINLOCK(psi_stub_lock);
static LIST_HEAD(mem_triggers);
static unsigned int active_stalls;
static u64 some_start_ns;
static u64 full_start_ns;
static u64 last_update_ns;
static u64 mem_total_ns[PSI_MEM_STATES];
static unsigned long mem_avg[PSI_MEM_STATES][PSI_AVG_PERIODS];

static void psi_stub_update_locked(u64 now)
{
	u64 delta[PSI_MEM_STATES] = { 0, 0 };
	u64 dt;
	int s, i;

	if (!last_update_ns) {
		last_update_ns = now;
		return;
	}
	if (now <= last_update_ns)
		return;

	dt = now - last_update_ns;

	if (active_stalls >= 1 && some_start_ns && now > some_start_ns) {
		delta[PSI_MEM_SOME] = now - some_start_ns;
		if (delta[PSI_MEM_SOME] > dt)
			delta[PSI_MEM_SOME] = dt;
		some_start_ns = now;
	}
	if (active_stalls >= 2 && full_start_ns && now > full_start_ns) {
		delta[PSI_MEM_FULL] = now - full_start_ns;
		if (delta[PSI_MEM_FULL] > dt)
			delta[PSI_MEM_FULL] = dt;
		full_start_ns = now;
	}

	for (s = 0; s < PSI_MEM_STATES; s++) {
		u64 cur = div64_u64(delta[s] * 10000ULL, dt);

		mem_total_ns[s] += delta[s];
		for (i = 0; i < PSI_AVG_PERIODS; i++) {
			u64 w = avg_window_ns[i];

			if (dt >= w) {
				mem_avg[s][i] = (unsigned long)cur;
			} else {
				u64 old = mem_avg[s][i];

				mem_avg[s][i] = (unsigned long)div64_u64(
					old * (w - dt) + cur * dt, w);
			}
		}
	}

	last_update_ns = now;
}

static void psi_stub_trigger_free(struct kref *kref)
{
	struct psi_stub_trigger *t =
		container_of(kref, struct psi_stub_trigger, refcount);

	kfree(t);
}

static int psi_stub_eval_triggers_locked(u64 now,
					 struct psi_stub_trigger **to_wake,
					 int max_wake)
{
	struct psi_stub_trigger *t;
	int nr_wake = 0;

	list_for_each_entry(t, &mem_triggers, node) {
		u64 total = mem_total_ns[t->state];

		if (!t->win_start_ns || now < t->win_start_ns) {
			t->win_start_ns = now;
			t->win_growth_ns = 0;
			t->last_total_ns = total;
			continue;
		}
		if (now - t->win_start_ns >= t->window_ns) {
			t->win_start_ns = now;
			t->win_growth_ns = 0;
		}
		if (total > t->last_total_ns)
			t->win_growth_ns += total - t->last_total_ns;
		t->last_total_ns = total;

		if (t->win_growth_ns >= t->threshold_ns) {
			if (!t->last_event_ns ||
			    now - t->last_event_ns >= t->window_ns) {
				if (nr_wake >= max_wake)
					continue;
				t->last_event_ns = now;
				atomic_set(&t->event, 1);
				kref_get(&t->refcount);
				to_wake[nr_wake++] = t;
			}
			t->win_start_ns = now;
			t->win_growth_ns = 0;
		}
	}

	return nr_wake;
}

static void psi_stub_wake_triggers(struct psi_stub_trigger **to_wake, int nr)
{
	int i;

	for (i = 0; i < nr; i++) {
		wake_up_interruptible(&to_wake[i]->event_wait);
		kref_put(&to_wake[i]->refcount, psi_stub_trigger_free);
	}
}

void psi_memstall_enter(unsigned long *flags)
{
	struct psi_stub_trigger *to_wake[PSI_STUB_WAKE_BATCH];
	unsigned long irqflags;
	int nr_wake;
	u64 now;

	*flags = current->flags & PF_MEMSTALL;
	if (*flags)
		return;
	current->flags |= PF_MEMSTALL;

	now = sched_clock();
	spin_lock_irqsave(&psi_stub_lock, irqflags);
	psi_stub_update_locked(now);
	nr_wake = psi_stub_eval_triggers_locked(now, to_wake,
						PSI_STUB_WAKE_BATCH);
	active_stalls++;
	if (active_stalls == 1)
		some_start_ns = now;
	else if (active_stalls == 2)
		full_start_ns = now;
	spin_unlock_irqrestore(&psi_stub_lock, irqflags);

	psi_stub_wake_triggers(to_wake, nr_wake);
}

void psi_memstall_leave(unsigned long *flags)
{
	struct psi_stub_trigger *to_wake[PSI_STUB_WAKE_BATCH];
	unsigned long irqflags;
	int nr_wake;
	u64 now;

	if (*flags)
		return;
	current->flags &= ~PF_MEMSTALL;

	now = sched_clock();
	spin_lock_irqsave(&psi_stub_lock, irqflags);
	psi_stub_update_locked(now);
	if (active_stalls > 0)
		active_stalls--;
	if (active_stalls < 2)
		full_start_ns = 0;
	if (active_stalls == 0)
		some_start_ns = 0;
	nr_wake = psi_stub_eval_triggers_locked(now, to_wake,
						PSI_STUB_WAKE_BATCH);
	spin_unlock_irqrestore(&psi_stub_lock, irqflags);

	psi_stub_wake_triggers(to_wake, nr_wake);
}

static void psi_stub_print_line(struct seq_file *m, const char *name,
				const unsigned long avg[PSI_AVG_PERIODS],
				u64 total_ns)
{
	seq_printf(m, "%s avg10=%lu.%02lu avg60=%lu.%02lu avg300=%lu.%02lu total=%llu\n",
		   name,
		   avg[0] / 100, avg[0] % 100,
		   avg[1] / 100, avg[1] % 100,
		   avg[2] / 100, avg[2] % 100,
		   (unsigned long long)div_u64(total_ns, NSEC_PER_USEC));
}

static int psi_stub_memory_show(struct seq_file *m, void *v)
{
	unsigned long avg[PSI_MEM_STATES][PSI_AVG_PERIODS];
	u64 total[PSI_MEM_STATES];
	unsigned long irqflags;
	u64 now = sched_clock();

	spin_lock_irqsave(&psi_stub_lock, irqflags);
	psi_stub_update_locked(now);
	memcpy(avg, mem_avg, sizeof(avg));
	memcpy(total, mem_total_ns, sizeof(total));
	spin_unlock_irqrestore(&psi_stub_lock, irqflags);

	psi_stub_print_line(m, "some", avg[PSI_MEM_SOME], total[PSI_MEM_SOME]);
	psi_stub_print_line(m, "full", avg[PSI_MEM_FULL], total[PSI_MEM_FULL]);
	return 0;
}

static int psi_stub_io_show(struct seq_file *m, void *v)
{
	static const unsigned long zero[PSI_AVG_PERIODS];

	psi_stub_print_line(m, "some", zero, 0);
	psi_stub_print_line(m, "full", zero, 0);
	return 0;
}

static int psi_stub_cpu_show(struct seq_file *m, void *v)
{
	static const unsigned long zero[PSI_AVG_PERIODS];

	psi_stub_print_line(m, "some", zero, 0);
	return 0;
}

static int psi_stub_memory_open(struct inode *inode, struct file *file)
{
	return single_open(file, psi_stub_memory_show, NULL);
}

static int psi_stub_io_open(struct inode *inode, struct file *file)
{
	return single_open(file, psi_stub_io_show, NULL);
}

static int psi_stub_cpu_open(struct inode *inode, struct file *file)
{
	return single_open(file, psi_stub_cpu_show, NULL);
}

static ssize_t psi_stub_memory_write(struct file *file,
				     const char __user *user_buf,
				     size_t nbytes, loff_t *ppos)
{
	struct seq_file *m = file->private_data;
	struct psi_stub_trigger *t;
	unsigned int threshold_us, window_us;
	unsigned long irqflags;
	char buf[32];
	int state;

	if (READ_ONCE(m->private))
		return -EBUSY;

	if (nbytes == 0 || nbytes >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, user_buf, nbytes))
		return -EFAULT;
	buf[nbytes] = '\0';

	if (sscanf(buf, "some %u %u", &threshold_us, &window_us) == 2)
		state = PSI_MEM_SOME;
	else if (sscanf(buf, "full %u %u", &threshold_us, &window_us) == 2)
		state = PSI_MEM_FULL;
	else
		return -EINVAL;

	if (window_us < WINDOW_MIN_US || window_us > WINDOW_MAX_US)
		return -EINVAL;
	if (threshold_us == 0 || threshold_us > window_us)
		return -EINVAL;

	t = kzalloc(sizeof(*t), GFP_KERNEL);
	if (!t)
		return -ENOMEM;

	t->state = state;
	t->threshold_ns = (u64)threshold_us * NSEC_PER_USEC;
	t->window_ns = (u64)window_us * NSEC_PER_USEC;
	atomic_set(&t->event, 0);
	init_waitqueue_head(&t->event_wait);
	kref_init(&t->refcount);

	spin_lock_irqsave(&psi_stub_lock, irqflags);
	if (m->private) {
		spin_unlock_irqrestore(&psi_stub_lock, irqflags);
		kfree(t);
		return -EBUSY;
	}
	t->last_total_ns = mem_total_ns[state];
	t->win_start_ns = sched_clock();
	list_add_tail(&t->node, &mem_triggers);
	smp_store_release(&m->private, t);
	spin_unlock_irqrestore(&psi_stub_lock, irqflags);

	return nbytes;
}

static __poll_t psi_stub_memory_poll(struct file *file, poll_table *wait)
{
	struct seq_file *m = file->private_data;
	struct psi_stub_trigger *t = smp_load_acquire(&m->private);

	if (!t)
		return DEFAULT_POLLMASK | EPOLLERR | EPOLLPRI;

	poll_wait(file, &t->event_wait, wait);
	if (atomic_cmpxchg(&t->event, 1, 0) == 1)
		return DEFAULT_POLLMASK | EPOLLPRI;

	return DEFAULT_POLLMASK;
}

static int psi_stub_memory_release(struct inode *inode, struct file *file)
{
	struct seq_file *m = file->private_data;
	struct psi_stub_trigger *t;
	unsigned long irqflags;

	spin_lock_irqsave(&psi_stub_lock, irqflags);
	t = m->private;
	m->private = NULL;
	if (t)
		list_del(&t->node);
	spin_unlock_irqrestore(&psi_stub_lock, irqflags);

	if (t) {
		wake_up_pollfree(&t->event_wait);
		kref_put(&t->refcount, psi_stub_trigger_free);
	}

	return single_release(inode, file);
}

static const struct file_operations psi_stub_memory_fops = {
	.open		= psi_stub_memory_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.write		= psi_stub_memory_write,
	.poll		= psi_stub_memory_poll,
	.release	= psi_stub_memory_release,
};

static const struct file_operations psi_stub_io_fops = {
	.open		= psi_stub_io_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= single_release,
};

static const struct file_operations psi_stub_cpu_fops = {
	.open		= psi_stub_cpu_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= single_release,
};

static int __init psi_stub_proc_init(void)
{
	proc_mkdir("pressure", NULL);
	proc_create("pressure/io", 0, NULL, &psi_stub_io_fops);
	proc_create("pressure/memory", 0, NULL, &psi_stub_memory_fops);
	proc_create("pressure/cpu", 0, NULL, &psi_stub_cpu_fops);
	return 0;
}
module_init(psi_stub_proc_init);

#endif
