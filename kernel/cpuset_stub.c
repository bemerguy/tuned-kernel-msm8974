/*
 * Zero-overhead cpuset cgroup & filesystem stub for homogeneous SMP (MSM8974).
 *
 * Satisfies Android libprocessgroup/init.rc mounts and group assignments at
 * /dev/cpuset without mutating task cpus_allowed masks or breaking affinity
 * across CPU hotplug cycles.
 */
#include <linux/cgroup.h>
#include <linux/cpumask.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>

struct cpuset_stub {
	struct cgroup_subsys_state css;
	spinlock_t lock;
	char cpus[16];
	char mems[8];
};

static struct cpuset_stub top_cpuset_stub = {
	.lock = __SPIN_LOCK_UNLOCKED(top_cpuset_stub.lock),
	.cpus = "0-3",
	.mems = "0",
};

static inline struct cpuset_stub *cgroup_cs_stub(struct cgroup *cgrp)
{
	return container_of(cgroup_subsys_state(cgrp, cpuset_subsys_id),
			    struct cpuset_stub, css);
}

static struct cgroup_subsys_state *cpuset_stub_create(struct cgroup *cgrp)
{
	struct cpuset_stub *cs, *parent;

	if (!cgrp->parent)
		return &top_cpuset_stub.css;

	parent = cgroup_cs_stub(cgrp->parent);
	cs = kzalloc(sizeof(*cs), GFP_KERNEL);
	if (!cs)
		return ERR_PTR(-ENOMEM);

	spin_lock_init(&cs->lock);
	spin_lock(&parent->lock);
	strlcpy(cs->cpus, parent->cpus, sizeof(cs->cpus));
	strlcpy(cs->mems, parent->mems, sizeof(cs->mems));
	spin_unlock(&parent->lock);
	return &cs->css;
}

static void cpuset_stub_destroy(struct cgroup *cgrp)
{
	struct cpuset_stub *cs = cgroup_cs_stub(cgrp);

	if (cs != &top_cpuset_stub)
		kfree(cs);
}

static int cpuset_stub_cpus_read(struct cgroup *cgrp, struct cftype *cft,
				 struct seq_file *m)
{
	struct cpuset_stub *cs = cgroup_cs_stub(cgrp);

	spin_lock(&cs->lock);
	seq_printf(m, "%s\n", cs->cpus);
	spin_unlock(&cs->lock);
	return 0;
}

static int cpuset_stub_cpus_write(struct cgroup *cgrp, struct cftype *cft,
				  const char *buf)
{
	struct cpuset_stub *cs = cgroup_cs_stub(cgrp);
	char tmp[sizeof(cs->cpus)];
	size_t len;

	strlcpy(tmp, strim((char *)buf), sizeof(tmp));
	len = strlen(tmp);
	if (!len)
		return -EINVAL;

	spin_lock(&cs->lock);
	memcpy(cs->cpus, tmp, len + 1);
	spin_unlock(&cs->lock);
	return 0;
}

static int cpuset_stub_mems_read(struct cgroup *cgrp, struct cftype *cft,
				 struct seq_file *m)
{
	struct cpuset_stub *cs = cgroup_cs_stub(cgrp);

	spin_lock(&cs->lock);
	seq_printf(m, "%s\n", cs->mems);
	spin_unlock(&cs->lock);
	return 0;
}

static int cpuset_stub_mems_write(struct cgroup *cgrp, struct cftype *cft,
				  const char *buf)
{
	struct cpuset_stub *cs = cgroup_cs_stub(cgrp);
	char tmp[sizeof(cs->mems)];
	size_t len;

	strlcpy(tmp, strim((char *)buf), sizeof(tmp));
	len = strlen(tmp);
	if (!len)
		return -EINVAL;

	spin_lock(&cs->lock);
	memcpy(cs->mems, tmp, len + 1);
	spin_unlock(&cs->lock);
	return 0;
}

static struct cftype cpuset_stub_files[] = {
	{
		.name = "cpus",
		.read_seq_string = cpuset_stub_cpus_read,
		.write_string = cpuset_stub_cpus_write,
		.max_write_len = 32,
	},
	{
		.name = "mems",
		.read_seq_string = cpuset_stub_mems_read,
		.write_string = cpuset_stub_mems_write,
		.max_write_len = 16,
	},
};

static int cpuset_stub_populate(struct cgroup_subsys *ss, struct cgroup *cgrp)
{
	return cgroup_add_files(cgrp, ss, cpuset_stub_files,
				ARRAY_SIZE(cpuset_stub_files));
}

struct cgroup_subsys cpuset_subsys = {
	.name = "cpuset",
	.create = cpuset_stub_create,
	.destroy = cpuset_stub_destroy,
	.allow_attach = subsys_cgroup_allow_attach,
	.populate = cpuset_stub_populate,
	.subsys_id = cpuset_subsys_id,
	.early_init = 1,
};

static struct dentry *cpuset_stub_mount(struct file_system_type *fs_type,
					int flags, const char *unused_dev_name,
					void *data)
{
	struct file_system_type *cgroup_fs = get_fs_type("cgroup");
	struct dentry *ret = ERR_PTR(-ENODEV);

	if (cgroup_fs) {
		char mountopts[] = "cpuset,noprefix";
		ret = cgroup_fs->mount(cgroup_fs, flags, unused_dev_name,
				       mountopts);
		put_filesystem(cgroup_fs);
	}
	return ret;
}

static struct file_system_type cpuset_stub_fs_type = {
	.name = "cpuset",
	.mount = cpuset_stub_mount,
};

static int __init cpuset_stub_init(void)
{
	return register_filesystem(&cpuset_stub_fs_type);
}
subsys_initcall(cpuset_stub_init);
