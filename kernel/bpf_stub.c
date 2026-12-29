/*
 * Minimal bpf(2) stub for Android 14 and newer on this 3.4 kernel.
 *
 * There is no eBPF here; every bpf() call fails with -ENOSYS, as before,
 * except for the two gpuWork maps.  Android 14's gpuservice
 * (libgpuwork, GpuWork::initialize) aborts when it cannot open those
 * pinned maps, and init restarts it every ~5 s forever, writing a
 * tombstone each time.  On kernels older than 4.14 libgpuwork does not
 * inspect the map fd, and it gives up quietly when the pinned program
 * (prog_gpuWork_*) cannot be opened, so handing it an inert fd for the
 * maps is enough to let it start and stay idle.
 *
 * Newer releases are built for a minimum kernel of 4.14 or later, so they
 * always check the flags and the key/value sizes of the map fd with
 * BPF_OBJ_GET_INFO_BY_FD and abort if that fails.  Report the layout of
 * gpuWork.h for our two fds; the pinned program is then missing as above.
 *
 * Every other command and path (netd, ConnectivityService, GpuMem, ...)
 * still gets -ENOSYS, so their behaviour does not change.
 */
#include <linux/anon_inodes.h>
#include <linux/err.h>
#include <linux/fcntl.h>
#include <linux/file.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/syscalls.h>
#include <linux/uaccess.h>

#define BPF_OBJ_GET_CMD			7
#define BPF_OBJ_GET_INFO_BY_FD_CMD	15

/* the fields of struct bpf_map_info that Linux 4.14 already had */
struct bpf_stub_info {
	u32 type;
	u32 id;
	u32 key_size;
	u32 value_size;
	u32 max_entries;
	u32 map_flags;
};

/* union bpf_attr as used by BPF_OBJ_GET_INFO_BY_FD */
struct bpf_stub_info_attr {
	u32 bpf_fd;
	u32 info_len;
	u64 info;
};

static const struct {
	const char *path;
	struct bpf_stub_info info;
} bpf_stub_maps[] = {
	/* BPF_MAP_TYPE_HASH, GpuIdUid -> UidTrackingInfo */
	{ "/sys/fs/bpf/map_gpuWork_gpu_work_map",
	  { 1, 1, 8, 32, 512, 0 } },
	/* BPF_MAP_TYPE_ARRAY, u32 -> GlobalData */
	{ "/sys/fs/bpf/map_gpuWork_gpu_work_global_data",
	  { 2, 2, 4, 8, 1, 0 } },
};

static const struct file_operations bpf_stub_fops = {
	.llseek		= noop_llseek,
};

static int bpf_stub_get_info(void __user *uattr, unsigned int size)
{
	struct bpf_stub_info_attr attr;
	const struct bpf_stub_info *info;
	struct file *file;

	if (size < sizeof(attr))
		return -ENOSYS;
	if (copy_from_user(&attr, uattr, sizeof(attr)))
		return -EFAULT;

	file = fget(attr.bpf_fd);
	if (!file)
		return -ENOSYS;
	/* the info is static, it outlives the file */
	info = file->f_op == &bpf_stub_fops ? file->private_data : NULL;
	fput(file);
	if (!info)
		return -ENOSYS;

	attr.info_len = min_t(u32, attr.info_len, sizeof(*info));
	if (copy_to_user((void __user *)(unsigned long)attr.info, info,
			 attr.info_len) ||
	    copy_to_user(uattr, &attr, sizeof(attr)))
		return -EFAULT;
	return 0;
}

SYSCALL_DEFINE3(bpf, int, cmd, void __user *, uattr, unsigned int, size)
{
	char path[64];
	u64 upath;
	long len;
	int i;

	if (cmd == BPF_OBJ_GET_INFO_BY_FD_CMD)
		return bpf_stub_get_info(uattr, size);
	if (cmd != BPF_OBJ_GET_CMD || size < sizeof(upath))
		return -ENOSYS;

	/* union bpf_attr: BPF_OBJ_GET starts with __aligned_u64 pathname */
	if (copy_from_user(&upath, uattr, sizeof(upath)))
		return -EFAULT;

	len = strncpy_from_user(path,
			(const char __user *)(unsigned long)upath, sizeof(path));
	if (len < 0)
		return len;
	if (len == sizeof(path))
		return -ENOSYS;

	for (i = 0; i < ARRAY_SIZE(bpf_stub_maps); i++)
		if (!strcmp(path, bpf_stub_maps[i].path))
			return anon_inode_getfd("bpf-map", &bpf_stub_fops,
						(void *)&bpf_stub_maps[i].info,
						O_RDWR | O_CLOEXEC);

	return -ENOSYS;
}
