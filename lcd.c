#include "lcd.h"
#include <linux/kconfig.h>
#include <linux/compiler_types.h>
#include <linux/version.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/uaccess.h>

#include "context.h"
#include "config.h"

#define LCD_D0  (1 << 0)
#define LCD_D1  (1 << 1)
#define LCD_D2  (1 << 2)
#define LCD_D3  (1 << 3)
#define LCD_D4  (1 << 4)
#define LCD_D5  (1 << 5)
#define LCD_D6  (1 << 6)
#define LCD_D7  (1 << 7)
#define LCD_RS  (1 << 8)
#define LCD_RW  (1 << 9)
#define LCD_E   (1 << 10)

enum LCD_flag
{
    LCD_FLAG_DISPLAY_ON     = 1 << 0,
    LCD_FLAG_CURSOR_VISIBLE = 1 << 1,
    LCD_FLAG_CURSOR_BLINK   = 1 << 2,
    LCD_FLAG_BACKLIGHT      = 1 << 3,
};

static const u32 pin_lcd_data_mask = (1 << LCD_GPIO_PIN_D4) | (1 << LCD_GPIO_PIN_D5) |
                                     (1 << LCD_GPIO_PIN_D6) | (1 << LCD_GPIO_PIN_D7);
static const u32 pin_lcd_mask      = (1 << LCD_GPIO_PIN_E)  | (1 << LCD_GPIO_PIN_RS) |
                                     (1 << LCD_GPIO_PIN_RW) | (1 << LCD_GPIO_PIN_D4) |
                                     (1 << LCD_GPIO_PIN_D5) | (1 << LCD_GPIO_PIN_D6) |
                                     (1 << LCD_GPIO_PIN_D7) | (1 << LCD_GPIO_PIN_BL);

static struct device_attribute lcd_backlight_attr = __ATTR(backlight, 0660, lcd_sysfs_show, lcd_sysfs_store);

static unsigned int lcd_state_flags = 0;
static struct kobject* k_lcd        = NULL;
static struct Context* ctx          = NULL;
static int dev_major                = 0;
static struct class* dev_class      = NULL;
static atomic_t dev_in_use          = ATOMIC_INIT(0);
static int cursor_col               = 0;
static int cursor_row               = 0;

static char dev_buffer[LCD_DEV_ESCAPE_SEQUENCE_MAX_LENGTH + 1] = {0};
static int  dev_buffer_index = 0;

enum lcd_parser_mode
{
    LCD_PARSER_CHAR_MODE,
    LCD_PARSER_ESCAPE_MODE,
};

static enum lcd_parser_mode parser_mode = LCD_PARSER_CHAR_MODE;

static const struct file_operations dev_fops = {
    .owner   = THIS_MODULE,
    .write   = lcd_dev_write,
    .open    = lcd_dev_open,
    .release = lcd_dev_release,
};

static void lcd_reset_escape_buffer(void)
{
    memset(dev_buffer, 0, sizeof(dev_buffer));
    dev_buffer_index = 0;
}

int lcd_init(struct Context* _ctx)
{
    int r;
    u32 data;

    ctx = _ctx;

    // 1. Abilita i pin LCD come GPIO su SEL2
    data = inl(ctx->lpc_gpio_use_sel2);
    data |= pin_lcd_mask;
    outl(data, ctx->lpc_gpio_use_sel2);

    // 2. Configura i pin LCD come OUTPUT (0 = output su GP_IO_SEL2)
    data = inl(ctx->lpc_gp_io_sel2);
    data &= ~pin_lcd_mask;
    outl(data, ctx->lpc_gp_io_sel2);

    lcd_reset();
    lcd_cmd_set_backlight_enable(1);

    r = lcd_dev_init();
    if (r != 0)
        goto LBL_FAILED;

    r = lcd_sysfs_init(&ctx->device->kobj);
    if (r != 0)
        goto LBL_FAILED_INIT_SYSFS;

    lcd_banner();
    return 0;

LBL_FAILED_INIT_SYSFS:
    lcd_dev_exit();

LBL_FAILED:
    lcd_state_flags = 0;
    ctx = NULL;
    return -1;
}

void lcd_exit(void)
{
    if (!ctx)
        return;

    lcd_cmd_set_backlight_enable(0);
    lcd_sysfs_exit();
    lcd_dev_exit();

    ctx = NULL;
}

int lcd_dev_init(void)
{
    struct device* device;

    dev_major = register_chrdev(0, LCD_DEV_NAME, &dev_fops);
    if (dev_major < 0) {
        pr_err("%s/lcd: failed to register major number\n", THIS_MODULE->name);
        return -1;
    }

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    dev_class = class_create(LCD_DEV_NAME);
#else
    dev_class = class_create(THIS_MODULE, LCD_DEV_NAME);
#endif
    if (IS_ERR_OR_NULL(dev_class)) {
        dev_class = NULL;
        unregister_chrdev(dev_major, LCD_DEV_NAME);
        dev_major = 0;
        return -1;
    }

    device = device_create(dev_class, NULL, MKDEV(dev_major, 0), NULL, LCD_DEV_NAME);
    if (IS_ERR_OR_NULL(device)) {
        class_destroy(dev_class);
        dev_class = NULL;
        unregister_chrdev(dev_major, LCD_DEV_NAME);
        dev_major = 0;
        return -1;
    }

    return 0;
}

void lcd_dev_exit(void)
{
    if (dev_class) {
        device_destroy(dev_class, MKDEV(dev_major, 0));
        class_destroy(dev_class);
        dev_class = NULL;
    }
    if (dev_major > 0) {
        unregister_chrdev(dev_major, LCD_DEV_NAME);
        dev_major = 0;
    }
}

int lcd_dev_open(struct inode *inode, struct file *file)
{
    if (atomic_cmpxchg(&dev_in_use, 0, 1))
        return -EBUSY;

    try_module_get(THIS_MODULE);
    return 0;
}

int lcd_dev_release(struct inode *inode, struct file *file)
{
    lcd_reset_escape_buffer();
    parser_mode = LCD_PARSER_CHAR_MODE;
    atomic_set(&dev_in_use, 0);
    module_put(THIS_MODULE);
    return 0;
}

ssize_t lcd_dev_read(struct file *file, char __user *buf, size_t count, loff_t *offset)
{
    return -EINVAL;
}

ssize_t lcd_dev_write(struct file *file, const char __user *buf, size_t count, loff_t *offset)
{
    unsigned long irq_flags;
    char kbuf[128];
    size_t to_copy, i;

    if (count == 0)
        return 0;

    to_copy = min(count, sizeof(kbuf));
    if (copy_from_user(kbuf, buf, to_copy))
        return -EFAULT;

    spin_lock_irqsave(&ctx->lock, irq_flags);
    for (i = 0; i < to_copy; ++i)
        lcd_cmd_write_char(kbuf[i]);
    spin_unlock_irqrestore(&ctx->lock, irq_flags);

    return to_copy;
}

int lcd_sysfs_init(struct kobject* root)
{
    int r;

    k_lcd = kobject_create_and_add("lcd", root);
    if (!k_lcd)
        return -1;

    r = sysfs_create_file(k_lcd, &lcd_backlight_attr.attr);
    if (r != 0) {
        kobject_put(k_lcd);
        k_lcd = NULL;
        return -1;
    }
    return 0;
}

void lcd_sysfs_exit(void)
{
    if (k_lcd) {
        sysfs_remove_file(k_lcd, &lcd_backlight_attr.attr);
        kobject_put(k_lcd);
        k_lcd = NULL;
    }
}

ssize_t lcd_sysfs_show(struct device* dev, struct device_attribute* attr, char* buff)
{
    if (strcmp(attr->attr.name, "backlight") == 0)
        return sysfs_emit(buff, "%d\n", (lcd_state_flags & LCD_FLAG_BACKLIGHT) ? 1 : 0);
    return 0;
}

ssize_t lcd_sysfs_store(struct device* dev, struct device_attribute* attr, const char* buffer, size_t buffer_size)
{
    unsigned long irq_flags;

    if (strcmp(attr->attr.name, "backlight") == 0 && buffer_size >= 1) {
        spin_lock_irqsave(&ctx->lock, irq_flags);
        if (buffer[0] == '1')
            lcd_cmd_set_backlight_enable(1);
        else if (buffer[0] == '0')
            lcd_cmd_set_backlight_enable(0);
        spin_unlock_irqrestore(&ctx->lock, irq_flags);
        return buffer_size;
    }
    return -ENODEV;
}

void lcd_reset(void)
{
    lcd_state_flags = 0;

    lcd_send_cmd(0x3);
    mdelay(5);
    lcd_send_cmd(0x3);
    udelay(100);
    lcd_send_cmd(0x3);
    mdelay(5);
    lcd_send_cmd(0x2);
    udelay(100);

    // 4 Bits / 2 Lines / 5x8
    lcd_send_cmd(LCD_D5 | LCD_D3 | LCD_D2);
    lcd_cmd_display_state(1, 0, 0);
    lcd_cmd_clear();
    lcd_cmd_entry_set_mode(1, 0);
}

void lcd_send_e(u32 state)
{
    u32 cur = inl(ctx->lpc_gp_lvl2);
    u32 bl_bit = cur & (1 << LCD_GPIO_PIN_BL);

    state = (state & ~(1 << LCD_GPIO_PIN_BL)) | bl_bit;

    state |= (1 << LCD_GPIO_PIN_E);
    outl(state, ctx->lpc_gp_lvl2);
    udelay(50);

    state &= ~(1 << LCD_GPIO_PIN_E);
    outl(state, ctx->lpc_gp_lvl2);
    udelay(50);
}

void lcd_send_cmd(u16 msg)
{
    u32 data = 0;
    u32 cur;

    if (msg & LCD_RS)
        data |= (1 << LCD_GPIO_PIN_RS);
    if (msg & LCD_RW)
        data |= (1 << LCD_GPIO_PIN_RW);

    // High nibble (4-bit mode)
    if (msg & LCD_D7) data |= (1 << LCD_GPIO_PIN_D7);
    if (msg & LCD_D6) data |= (1 << LCD_GPIO_PIN_D6);
    if (msg & LCD_D5) data |= (1 << LCD_GPIO_PIN_D5);
    if (msg & LCD_D4) data |= (1 << LCD_GPIO_PIN_D4);

    lcd_send_e(data);

    data &= ~pin_lcd_data_mask;

    // Low nibble
    if (msg & LCD_D3) data |= (1 << LCD_GPIO_PIN_D7);
    if (msg & LCD_D2) data |= (1 << LCD_GPIO_PIN_D6);
    if (msg & LCD_D1) data |= (1 << LCD_GPIO_PIN_D5);
    if (msg & LCD_D0) data |= (1 << LCD_GPIO_PIN_D4);

    lcd_send_e(data);

    // Clear data/control pins preserving backlight bit
    cur = inl(ctx->lpc_gp_lvl2) & (1 << LCD_GPIO_PIN_BL);
    outl(cur, ctx->lpc_gp_lvl2);
}

void lcd_cmd_clear(void)
{
    lcd_send_cmd(LCD_D0);
    mdelay(2);
    cursor_col = 0;
    cursor_row = 0;
}

void lcd_cmd_display_state(int display_enable, int cursor_visible, int cursor_blink)
{
    u16 msg = LCD_D3;

    if (display_enable) {
        msg |= LCD_D2;
        lcd_state_flags |= LCD_FLAG_DISPLAY_ON;
    } else {
        lcd_state_flags &= ~LCD_FLAG_DISPLAY_ON;
    }

    if (cursor_visible) {
        msg |= LCD_D1;
        lcd_state_flags |= LCD_FLAG_CURSOR_VISIBLE;
    } else {
        lcd_state_flags &= ~LCD_FLAG_CURSOR_VISIBLE;
    }

    if (cursor_blink) {
        msg |= LCD_D0;
        lcd_state_flags |= LCD_FLAG_CURSOR_BLINK;
    } else {
        lcd_state_flags &= ~LCD_FLAG_CURSOR_BLINK;
    }

    lcd_send_cmd(msg);
}

void lcd_cmd_entry_set_mode(int cursor_move_left, int display_shift)
{
    u16 msg = LCD_D2;
    if (cursor_move_left)
        msg |= LCD_D1;
    if (display_shift)
        msg |= LCD_D0;
    lcd_send_cmd(msg);
}

void lcd_cmd_set_cursor_pos(int col, int row)
{
    u16 msg = LCD_D7;
    if (row == 1)
        msg += 0x40;
    msg += col;
    lcd_send_cmd(msg);

    cursor_col = col;
    cursor_row = row;
}

void lcd_cmd_set_cursor_blink(int enable)
{
    lcd_cmd_display_state(lcd_state_flags & LCD_FLAG_DISPLAY_ON,
                          lcd_state_flags & LCD_FLAG_CURSOR_VISIBLE,
                          enable);
}

void lcd_cmd_set_cursor_visible(int visible)
{
    lcd_cmd_display_state(lcd_state_flags & LCD_FLAG_DISPLAY_ON,
                          visible,
                          lcd_state_flags & LCD_FLAG_CURSOR_BLINK);
}

void lcd_cmd_set_display_enable(int enable)
{
    lcd_cmd_display_state(enable,
                          lcd_state_flags & LCD_FLAG_CURSOR_VISIBLE,
                          lcd_state_flags & LCD_FLAG_CURSOR_BLINK);
}

void lcd_cmd_set_backlight_enable(int enable)
{
    u32 data = inl(ctx->lpc_gp_lvl2);
    if (enable) {
        data &= ~(1 << LCD_GPIO_PIN_BL);
        lcd_state_flags |= LCD_FLAG_BACKLIGHT;
    } else {
        data |= (1 << LCD_GPIO_PIN_BL);
        lcd_state_flags &= ~LCD_FLAG_BACKLIGHT;
    }
    outl(data, ctx->lpc_gp_lvl2);
    udelay(500);
}

static int lcd_process_escape(void)
{
    if (strcmp("[2J", dev_buffer) == 0) { lcd_cmd_clear(); return 1; }
    if (strcmp("[H",  dev_buffer) == 0) { lcd_cmd_set_cursor_pos(0, 0); return 1; }
    if (strcmp("[LC", dev_buffer) == 0) { lcd_cmd_set_cursor_visible(1); return 1; }
    if (strcmp("[Lc", dev_buffer) == 0) { lcd_cmd_set_cursor_visible(0); return 1; }
    if (strcmp("[LB", dev_buffer) == 0) { lcd_cmd_set_cursor_blink(1); return 1; }
    if (strcmp("[Lb", dev_buffer) == 0) { lcd_cmd_set_cursor_blink(0); return 1; }
    if (strcmp("[L+", dev_buffer) == 0) { lcd_cmd_set_backlight_enable(1); return 1; }
    if (strcmp("[L-", dev_buffer) == 0) { lcd_cmd_set_backlight_enable(0); return 1; }
    if (strcmp("[LD", dev_buffer) == 0) { lcd_cmd_set_display_enable(1); return 1; }
    if (strcmp("[Ld", dev_buffer) == 0) { lcd_cmd_set_display_enable(0); return 1; }
    return 0;
}

void lcd_cmd_write_char(char c)
{
    if (parser_mode == LCD_PARSER_ESCAPE_MODE) {
        dev_buffer[dev_buffer_index++] = c;
        dev_buffer[dev_buffer_index] = 0;

        if (lcd_process_escape()) {
            lcd_reset_escape_buffer();
            parser_mode = LCD_PARSER_CHAR_MODE;
        } else if (dev_buffer_index >= LCD_DEV_ESCAPE_SEQUENCE_MAX_LENGTH) {
            lcd_reset_escape_buffer();
            parser_mode = LCD_PARSER_CHAR_MODE;
        }
        return;
    }

    switch (c) {
        case LCD_ESCAPE_CHAR:
            lcd_reset_escape_buffer();
            parser_mode = LCD_PARSER_ESCAPE_MODE;
            break;

        case '\n':
            lcd_cmd_set_cursor_pos(0, !cursor_row);
            break;

        default:
            lcd_send_cmd(LCD_RS | (u8)c);
            ++cursor_col;
            if (cursor_col >= LCD_COLS)
                lcd_cmd_set_cursor_pos(0, !cursor_row);
            break;
    }
}

void lcd_cmd_write_string(const char* str)
{
    int i;
    for (i = 0; str[i] != 0; ++i)
        lcd_cmd_write_char(str[i]);
}

void lcd_banner(void)
{
    int pad;

    lcd_cmd_set_cursor_blink(0);
    lcd_cmd_set_cursor_visible(0);

    pad = max(0, (int)(LCD_COLS - strlen("ReadyNAS RN314")) / 2);
    lcd_cmd_set_cursor_pos(pad, 0);
    lcd_cmd_write_string("ReadyNAS RN314");

    pad = max(0, (int)(LCD_COLS - strlen("ZimaOS Ready")) / 2);
    lcd_cmd_set_cursor_pos(pad, 1);
    lcd_cmd_write_string("ZimaOS Ready");
}
