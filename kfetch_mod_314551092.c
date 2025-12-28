#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/mm.h>
#include <linux/utsname.h>
#include <linux/ktime.h>
#include <linux/sched/signal.h>
#include <linux/slab.h>      // for kmalloc, kzalloc, kfree, kasprintf
#include <linux/uaccess.h>   // for copy_to_user, copy_from_user
#include <linux/miscdevice.h>
#include <linux/mutex.h>

// Mask
#define KFETCH_NUM_INFO 6
#define KFETCH_RELEASE   (1 << 0)
#define KFETCH_NUM_CPUS  (1 << 1)
#define KFETCH_CPU_MODEL (1 << 2)
#define KFETCH_MEM       (1 << 3)
#define KFETCH_UPTIME    (1 << 4)
#define KFETCH_NUM_PROCS (1 << 5)
#define KFETCH_FULL_INFO ((1 << KFETCH_NUM_INFO) - 1)

// 1. 宣告 Mutex
static DEFINE_MUTEX(kfetch_lock);

// 2. 儲存當前設定的 Mask (預設顯示全部)
static int kfetch_mask = KFETCH_FULL_INFO;

// 3. 輸出 Buffer (建議開大一點，例如 1KB 或 4KB)
#define KFETCH_BUF_SIZE 1024
static char kfetch_buf[KFETCH_BUF_SIZE];

static const char *kfetch_logo[] = {
    "                   ", 
    "        .-.        ",
    "       (.. |       ",
    "       <>  |        ",
    "      / --- \\     ",
    "     ( |   | )     ",
    "   |\\\\_)__(_//|     ",
    "  <__)------(__>   ",
};
#define LOGO_LINES 8

static ssize_t kfetch_read(struct file *file, char __user *buf, size_t count, loff_t *ppos) {
    
    // for "cat" interface, if offset != 0 --> means all data have been read
    if (*ppos > 0) return 0;

    char *ptr = kfetch_buf;
    int len = 0, ret = 0;

    char *info_list[8] = {NULL};
    int info_cnt = 0;

    struct new_utsname *uts = utsname();
    struct sysinfo si;
    si_meminfo(&si);

    //-------- get info ----------------------------

    // hostname
    info_list[info_cnt++] = kasprintf(GFP_KERNEL, "%s", uts->nodename);

    // separator
    size_t host_name_len = strlen(uts->nodename);
    char *sep = kzalloc(host_name_len + 1, GFP_KERNEL);
    if(sep){
        memset(sep, '-', host_name_len);
        info_list[info_cnt++] = sep;
    }
    else{ pr_err("kfetch: Failed to allocate memory (separator)\n"); }

    // kernel release
    if(kfetch_mask & KFETCH_RELEASE){
        info_list[info_cnt++] = kasprintf(GFP_KERNEL, "Kernel:   %s", uts->release);
    }

    // CPU
    if (kfetch_mask & KFETCH_CPU_MODEL) {
        info_list[info_cnt++] = kasprintf(GFP_KERNEL, "CPU:   RISC-V Processor");
    }

    // CPUs
    if (kfetch_mask & KFETCH_NUM_CPUS) {
        info_list[info_cnt++] = kasprintf(GFP_KERNEL, "CPUs:   %d / %d", num_online_cpus(), num_possible_cpus());
    }

    // Memory
    if (kfetch_mask & KFETCH_MEM) {
        unsigned long free_mb = (si.freeram * si.mem_unit) / 1024 / 1024;
        unsigned long total_mb = (si.totalram * si.mem_unit) / 1024 / 1024;
        info_list[info_cnt++] = kasprintf(GFP_KERNEL, "Mem:   %lu / %lu MB", free_mb, total_mb);
    }

    // proc
    if(kfetch_mask & KFETCH_NUM_PROCS){
        struct task_struct *p, *t;
        int procs = 0;
        rcu_read_lock();
        for_each_process_thread(p, t) {
            procs++;
        }
        rcu_read_unlock();
        info_list[info_cnt++] = kasprintf(GFP_KERNEL, "Procs:   %d", procs);
    }

    // uptime
    if (kfetch_mask & KFETCH_UPTIME) {
        time64_t uptime_sec = ktime_get_boottime_seconds();
        unsigned long uptime_min = uptime_sec / 60;
        
        info_list[info_cnt++] = kasprintf(GFP_KERNEL, "Uptime:   %lu mins", uptime_min);
    }

    //----------- output combination -----------------
    for(int i=0; i<LOGO_LINES; i++){
        // logo
        len += scnprintf(ptr + len, KFETCH_BUF_SIZE - len, "%s", kfetch_logo[i]);

        if (i < info_cnt) {
            len += scnprintf(ptr + len, KFETCH_BUF_SIZE - len, "%s", info_list[i]);
        }

        len += scnprintf(ptr + len, KFETCH_BUF_SIZE - len, "\n");
    }

    if(len > count) len = count;

    if (copy_to_user(buf, kfetch_buf, len)) {
        pr_alert("Failed to copy data to user");
        return 0;
    }

    for (int i = 0; i < 8; i++) {
        if (info_list[i]) {
            kfree(info_list[i]); // 釋放每一行
        }
    }

    *ppos += len;

    return len;
}

static ssize_t kfetch_write(struct file *filp,
                            const char __user *buffer,
                            size_t length,
                            loff_t *offset)
{
    int mask_info;

    if (copy_from_user(&mask_info, buffer, length)) {
        pr_alert("Failed to copy data from user");
        return 0;
    }

    /* setting the information mask */
    kfetch_mask = mask_info;
    
    return sizeof(int);
}

static int kfetch_open(struct inode *inode, struct file *file)
{
    // 嘗試上鎖，如果不成功 (有人在使用)，則回傳 -EBUSY
    if (!mutex_trylock(&kfetch_lock)) {
        return -EBUSY;
    }
    return 0;
}

static int kfetch_release(struct inode *inode, struct file *file)
{
    // 釋放鎖，讓下一個人可以用
    mutex_unlock(&kfetch_lock);
    return 0;
}

const static struct file_operations kfetch_ops = {
    .owner   = THIS_MODULE,
    .read    = kfetch_read,    
    .write   = kfetch_write,
    .open    = kfetch_open,
    .release = kfetch_release,
};
static struct miscdevice kfetch_misc_device = {
    .minor = MISC_DYNAMIC_MINOR, 
    .name = "kfetch",           
    .fops = &kfetch_ops,        
};


static int __init kfetch_init(void) {
    int ret;

    // 向核心註冊 Misc Device
    ret = misc_register(&kfetch_misc_device);
    
    return 0;
}

static void __exit kfetch_exit(void) {
    // 向核心註銷 Misc Device
    misc_deregister(&kfetch_misc_device);
}

module_init(kfetch_init);
module_exit(kfetch_exit);
MODULE_LICENSE("GPL");