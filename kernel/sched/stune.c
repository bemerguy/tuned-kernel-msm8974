/*
 * Lightweight schedtune cgroup controller for homogeneous SMP (MSM8974).
 *
 * Tracks Android's real-time process role transitions (/dev/stune/{top-app,
 * foreground,background,rt}) in task->stune_role with O(1) zero-indirection
 * reads on scheduler/cpufreq hot paths, and exposes counters for validation.
 */
#include <linux/cgroup.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/string.h>

struct schedtune {
	struct cgroup_subsys_state css;
	s64 boost;
	u64 prefer_idle;
	atomic64_t attaches;
	u8 role;
};

static struct schedtune root_schedtune = {
	.role = STUNE_ROOT,
};

static inline struct schedtune *cgroup_st(struct cgroup *cgrp)
{
	return container_of(cgroup_subsys_state(cgrp, schedtune_subsys_id),
			    struct schedtune, css);
}

static struct cgroup_subsys_state *stune_create(struct cgroup *cgrp)
{
	struct schedtune *st;

	if (!cgrp->parent)
		return &root_schedtune.css;

	st = kzalloc(sizeof(*st), GFP_KERNEL);
	if (!st)
		return ERR_PTR(-ENOMEM);

	st->role = STUNE_OTHER;
	return &st->css;
}

static void stune_destroy(struct cgroup *cgrp)
{
	struct schedtune *st = cgroup_st(cgrp);

	if (st != &root_schedtune)
		kfree(st);
}

static void stune_attach(struct cgroup *cgrp, struct cgroup_taskset *tset)
{
	struct schedtune *st = cgroup_st(cgrp);
	struct task_struct *task;
	long n = 0;

	cgroup_taskset_for_each(task, cgrp, tset) {
		sched_stune_set_role(task, st->role);
		n++;
	}
	if (n)
		atomic64_add(n, &st->attaches);
}

static s64 stune_boost_read(struct cgroup *cgrp, struct cftype *cft)
{
	return cgroup_st(cgrp)->boost;
}

static int stune_boost_write(struct cgroup *cgrp, struct cftype *cft, s64 val)
{
	if (val < -100 || val > 100)
		return -EINVAL;
	cgroup_st(cgrp)->boost = val;
	return 0;
}

static u64 stune_prefer_idle_read(struct cgroup *cgrp, struct cftype *cft)
{
	return cgroup_st(cgrp)->prefer_idle;
}

static int stune_prefer_idle_write(struct cgroup *cgrp, struct cftype *cft,
				   u64 val)
{
	if (val > 1)
		return -EINVAL;
	cgroup_st(cgrp)->prefer_idle = val;
	return 0;
}

static u64 stune_attaches_read(struct cgroup *cgrp, struct cftype *cft)
{
	return (u64)atomic64_read(&cgroup_st(cgrp)->attaches);
}

static u64 stune_role_read(struct cgroup *cgrp, struct cftype *cft)
{
	return cgroup_st(cgrp)->role;
}

static int stune_stats_read(struct cgroup *cgrp, struct cftype *cft,
			    struct seq_file *m)
{
	seq_printf(m, "sched_stune_boost %u\n", sysctl_sched_stune_boost);
	seq_printf(m, "preempt_top %lld\n",
		   (long long)atomic64_read(&stune_preempt_top));
	seq_printf(m, "hold_top %lld\n",
		   (long long)atomic64_read(&stune_hold_top));
	return 0;
}

static int stune_reset_stats_write(struct cgroup *cgrp, struct cftype *cft,
				   u64 val)
{
	atomic64_set(&stune_preempt_top, 0);
	atomic64_set(&stune_hold_top, 0);
	return 0;
}

static struct cftype stune_files[] = {
	{
		.name = "boost",
		.read_s64 = stune_boost_read,
		.write_s64 = stune_boost_write,
	},
	{
		.name = "prefer_idle",
		.read_u64 = stune_prefer_idle_read,
		.write_u64 = stune_prefer_idle_write,
	},
	{
		.name = "attaches",
		.read_u64 = stune_attaches_read,
	},
	{
		.name = "role",
		.read_u64 = stune_role_read,
	},
};

static struct cftype stune_root_files[] = {
	{
		.name = "stats",
		.read_seq_string = stune_stats_read,
	},
	{
		.name = "reset_stats",
		.write_u64 = stune_reset_stats_write,
	},
};

static int stune_populate(struct cgroup_subsys *ss, struct cgroup *cgrp)
{
	struct schedtune *st = cgroup_st(cgrp);
	int err;

	if (cgrp->parent && cgrp->dentry) {
		const char *name = cgrp->dentry->d_name.name;

		if (!strcmp(name, "top-app")) {
			st->role = STUNE_TOP_APP;
			st->prefer_idle = 1;
		} else if (!strcmp(name, "foreground")) {
			st->role = STUNE_FOREGROUND;
		} else if (!strcmp(name, "background")) {
			st->role = STUNE_BACKGROUND;
		} else if (!strcmp(name, "rt")) {
			st->role = STUNE_RT;
			st->prefer_idle = 1;
		} else {
			st->role = STUNE_OTHER;
		}
	}

	err = cgroup_add_files(cgrp, ss, stune_files, ARRAY_SIZE(stune_files));
	if (err)
		return err;

	if (!cgrp->parent)
		err = cgroup_add_files(cgrp, ss, stune_root_files,
				       ARRAY_SIZE(stune_root_files));
	return err;
}

struct cgroup_subsys schedtune_subsys = {
	.name = "schedtune",
	.create = stune_create,
	.destroy = stune_destroy,
	.attach = stune_attach,
	.allow_attach = subsys_cgroup_allow_attach,
	.populate = stune_populate,
	.subsys_id = schedtune_subsys_id,
	.early_init = 1,
};
