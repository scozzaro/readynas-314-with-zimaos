#include "buttons.h"
#include <linux/version.h>
#include <linux/module.h>
#include <linux/timer.h>
#include <linux/io.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/kmod.h>

#include "config.h"

static struct Context* ctx = NULL;
static struct kobject* sysfs_buttons = NULL;
static struct timer_list buttons_check_timer;

struct Button
{
    const char* name;
    int state;
    char* cmdline;
    struct work_struct work;
    spinlock_t lock;
};

static struct Button backup_button = {
    .name = "Backup",
    .state = 0,
    .cmdline = NULL,
    .lock = __SPIN_LOCK_UNLOCKED(backup_button.lock),
};

static struct Button reset_button = {
    .name = "Reset",
    .state = 0,
    .cmdline = NULL,
    .lock = __SPIN_LOCK_UNLOCKED(reset_button.lock),
};

static struct device_attribute sysfs_backup_cmdline_attr = __ATTR(backup_cmdline, 0660, buttons_sysfs_show, buttons_sysfs_store);
static struct device_attribute sysfs_reset_cmdline_attr  = __ATTR(reset_cmdline,  0660, buttons_sysfs_show, buttons_sysfs_store);

static inline void button_set_cmdline(struct Button* b, char* cmdline)
{
    unsigned long flags;
    char* old;

    spin_lock_irqsave(&b->lock, flags);
    old = b->cmdline;
    b->cmdline = cmdline;
    spin_unlock_irqrestore(&b->lock, flags);

    kfree(old);
}

static inline void button_clear(struct Button* b)
{
    unsigned long flags;
    char* old;

    spin_lock_irqsave(&b->lock, flags);
    b->state = 0;
    old = b->cmdline;
    b->cmdline = NULL;
    spin_unlock_irqrestore(&b->lock, flags);

    kfree(old);
}

static inline void button_set_state(struct Button* b, int state)
{
    unsigned long flags;

    if (state) {
        spin_lock_irqsave(&b->lock, flags);
        if (b->cmdline)
            schedule_work(&b->work);
        spin_unlock_irqrestore(&b->lock, flags);
    }
    b->state = state;
}

int buttons_init(struct Context* _ctx)
{
    int r;
    u32 data;
    const u32 buttons_pin_mask = (1U << BUTTON_GPIO_PIN_BACKUP) | (1U << BUTTON_GPIO_PIN_RESET);

    ctx = _ctx;

    data = inl(ctx->lpc_gpio_use_sel);
    data |= buttons_pin_mask;
    outl(data, ctx->lpc_gpio_use_sel);

    data = inl(ctx->lpc_gp_io_sel);
    data |= buttons_pin_mask;
    outl(data, ctx->lpc_gp_io_sel);

    INIT_WORK(&backup_button.work, button_work_cmd);
    INIT_WORK(&reset_button.work, button_work_cmd);

    timer_setup(&buttons_check_timer, buttons_check_timer_callback, 0);
    mod_timer(&buttons_check_timer, jiffies + msecs_to_jiffies(100));

    r = buttons_sysfs_init();
    if (r != 0)
        goto LBL_FAILED_SYSFS_INIT;

    return 0;

LBL_FAILED_SYSFS_INIT:
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 15, 0)
    timer_delete_sync(&buttons_check_timer);
#else
    del_timer_sync(&buttons_check_timer);
#endif
    flush_work(&backup_button.work);
    flush_work(&reset_button.work);
    return -1;
}

void buttons_exit(void)
{
    if (!ctx)
        return;

    buttons_sysfs_exit();

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 15, 0)
    timer_delete_sync(&buttons_check_timer);
#else
    del_timer_sync(&buttons_check_timer);
#endif
    flush_work(&backup_button.work);
    flush_work(&reset_button.work);

    button_clear(&backup_button);
    button_clear(&reset_button);
    ctx = NULL;
}

int buttons_sysfs_init(void)
{
    int r;

    sysfs_buttons = kobject_create_and_add("buttons", &ctx->device->kobj);
    if (!sysfs_buttons)
        return -1;

    r = sysfs_create_file(sysfs_buttons, &sysfs_backup_cmdline_attr.attr);
    if (r != 0)
        goto LBL_FAILED_BACKUP;

    r = sysfs_create_file(sysfs_buttons, &sysfs_reset_cmdline_attr.attr);
    if (r != 0)
        goto LBL_FAILED_RESET;

    return 0;

LBL_FAILED_RESET:
    sysfs_remove_file(sysfs_buttons, &sysfs_backup_cmdline_attr.attr);
LBL_FAILED_BACKUP:
    kobject_put(sysfs_buttons);
    sysfs_buttons = NULL;
    return -1;
}

void buttons_sysfs_exit(void)
{
    if (!sysfs_buttons)
        return;

    sysfs_remove_file(sysfs_buttons, &sysfs_reset_cmdline_attr.attr);
    sysfs_remove_file(sysfs_buttons, &sysfs_backup_cmdline_attr.attr);
    kobject_put(sysfs_buttons);
    sysfs_buttons = NULL;
}

ssize_t buttons_sysfs_show(struct device* dev, struct device_attribute* attr, char* buff)
{
    ssize_t sz = 0;
    unsigned long flags;
    struct Button* b;

    if (strcmp("backup_cmdline", attr->attr.name) == 0)
        b = &backup_button;
    else if (strcmp("reset_cmdline", attr->attr.name) == 0)
        b = &reset_button;
    else
        return -EAGAIN;

    spin_lock_irqsave(&b->lock, flags);
    if (b->cmdline)
        sz = sysfs_emit(buff, "%s\n", b->cmdline);
    spin_unlock_irqrestore(&b->lock, flags);

    return sz;
}

ssize_t buttons_sysfs_store(struct device* dev, struct device_attribute* attr, const char* buffer, size_t buffer_size)
{
    char* cmdline;
    size_t cmdline_sz = buffer_size;

    if (buffer_size == 0)
        return 0;

    if (buffer[buffer_size - 1] == '\n')
        --cmdline_sz;

    cmdline = kstrndup(buffer, cmdline_sz, GFP_KERNEL);
    if (!cmdline)
        return -ENOMEM;

    if (strcmp("backup_cmdline", attr->attr.name) == 0) {
        button_set_cmdline(&backup_button, cmdline);
    } else if (strcmp("reset_cmdline", attr->attr.name) == 0) {
        button_set_cmdline(&reset_button, cmdline);
    } else {
        kfree(cmdline);
        return -ENODEV;
    }

    return buffer_size;
}

void buttons_check_timer_callback(struct timer_list* t)
{
    unsigned long irqdata;
    u32 data;
    int state;

    spin_lock_irqsave(&ctx->lock, irqdata);
    data = inl(ctx->lpc_gp_lvl);
    spin_unlock_irqrestore(&ctx->lock, irqdata);

    state = !(data & (1U << BUTTON_GPIO_PIN_BACKUP));
    if (state != backup_button.state)
        button_set_state(&backup_button, state);

    state = !(data & (1U << BUTTON_GPIO_PIN_RESET));
    if (state != reset_button.state)
        button_set_state(&reset_button, state);

    mod_timer(&buttons_check_timer, jiffies + msecs_to_jiffies(100));
}

void button_work_cmd(struct work_struct* work)
{
    struct Button* button = container_of(work, struct Button, work);
    char* cmd_copy = NULL;
    char* argv[4];
    char* envp[4];
    unsigned long flags;

    spin_lock_irqsave(&button->lock, flags);
    if (button->cmdline)
        cmd_copy = kstrdup(button->cmdline, GFP_ATOMIC);
    spin_unlock_irqrestore(&button->lock, flags);

    if (!cmd_copy)
        return;

    argv[0] = "/bin/sh";
    argv[1] = "-c";
    argv[2] = cmd_copy;
    argv[3] = NULL;

    envp[0] = "HOME=/";
    envp[1] = "TERM=linux";
    envp[2] = "PATH=/sbin:/usr/sbin:/bin:/usr/bin";
    envp[3] = NULL;

    call_usermodehelper(argv[0], argv, envp, UMH_WAIT_PROC);
    kfree(cmd_copy);
}
