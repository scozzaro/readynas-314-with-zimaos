#include "led.h"
#include <linux/io.h>
#include <linux/module.h>
#include "config.h"

static struct device_attribute led_backup_attr = __ATTR(backup, 0660, led_sysfs_show, led_sysfs_store);
static struct device_attribute led_power_attr  = __ATTR(power,  0660, led_sysfs_show, led_sysfs_store);
static struct device_attribute led_disk_0_attr = __ATTR(disk1,  0660, led_sysfs_show, led_sysfs_store);
static struct device_attribute led_disk_1_attr = __ATTR(disk2,  0660, led_sysfs_show, led_sysfs_store);
static struct device_attribute led_disk_2_attr = __ATTR(disk3,  0660, led_sysfs_show, led_sysfs_store);
static struct device_attribute led_disk_3_attr = __ATTR(disk4,  0660, led_sysfs_show, led_sysfs_store);

static struct Context* ctx    = NULL;
static struct kobject* k_leds = NULL;
static const int led_gpio[6] = {
    LED_GPIO_PIN_BACKUP,
    LED_GPIO_PIN_POWER,
    LED_GPIO_PIN_DISK0,
    LED_GPIO_PIN_DISK1,
    LED_GPIO_PIN_DISK2,
    LED_GPIO_PIN_DISK3,
};

static const u32 pin_led_mask = (1U << LED_GPIO_PIN_BACKUP) | (1U << LED_GPIO_PIN_POWER) |
                                (1U << LED_GPIO_PIN_DISK0)  | (1U << LED_GPIO_PIN_DISK1) |
                                (1U << LED_GPIO_PIN_DISK2)  | (1U << LED_GPIO_PIN_DISK3);

int led_init(struct Context* _ctx)
{
    u32 data;
    int r;

    ctx = _ctx;

    data = inl(ctx->lpc_gpio_use_sel);
    data |= pin_led_mask;
    outl(data, ctx->lpc_gpio_use_sel);

    data = inl(ctx->lpc_gp_io_sel);
    data &= ~pin_led_mask;
    outl(data, ctx->lpc_gp_io_sel);

    data = inl(ctx->lpc_gp_lvl);
    data |= pin_led_mask;
    outl(data, ctx->lpc_gp_lvl);

    data = inl(ctx->lpc_gpo_blink);
    data &= ~pin_led_mask;
    outl(data, ctx->lpc_gpo_blink);

    r = led_sysfs_init(&ctx->device->kobj);
    if (r != 0)
        return -1;

    led_set_mode(LED_POWER, LED_MODE_ON);
    return 0;
}

void led_exit(void)
{
    if (!ctx)
        return;

    led_set_all_to_mode(LED_MODE_OFF);
    led_sysfs_exit();
    ctx = NULL;
}

enum Led_mode led_get_mode(enum Led led)
{
    u32 lvl, blink;
    unsigned long flags;
    int pin = led_gpio[led];

    spin_lock_irqsave(&ctx->lock, flags);
    lvl   = inl(ctx->lpc_gp_lvl);
    blink = inl(ctx->lpc_gpo_blink);
    spin_unlock_irqrestore(&ctx->lock, flags);

    if ((lvl & (1U << pin)) == 0)
        return (blink & (1U << pin)) ? LED_MODE_BLINK : LED_MODE_ON;

    return LED_MODE_OFF;
}

void led_set_mode(enum Led led, enum Led_mode mode)
{
    u32 data;
    int pin = led_gpio[led];
    u32 bit = (1U << pin);

    switch (mode) {
        case LED_MODE_OFF:
            data = inl(ctx->lpc_gp_lvl) | bit;
            outl(data, ctx->lpc_gp_lvl);

            data = inl(ctx->lpc_gpo_blink) & ~bit;
            outl(data, ctx->lpc_gpo_blink);
            break;

        case LED_MODE_ON:
            data = inl(ctx->lpc_gp_lvl) & ~bit;
            outl(data, ctx->lpc_gp_lvl);

            data = inl(ctx->lpc_gpo_blink) & ~bit;
            outl(data, ctx->lpc_gpo_blink);
            break;

        case LED_MODE_BLINK:
            data = inl(ctx->lpc_gp_lvl) & ~bit;
            outl(data, ctx->lpc_gp_lvl);

            data = inl(ctx->lpc_gpo_blink) | bit;
            outl(data, ctx->lpc_gpo_blink);
            break;
    }
}

void led_set_all_to_mode(enum Led_mode mode)
{
    int i;
    for (i = 0; i < 6; ++i)
        led_set_mode(i, mode);
}

enum Led led_from_name(const char* name)
{
    if (strcmp("backup", name) == 0) return LED_BACKUP;
    if (strcmp("power",  name) == 0) return LED_POWER;
    if (strcmp("disk1",  name) == 0) return LED_DISK_1;
    if (strcmp("disk2",  name) == 0) return LED_DISK_2;
    if (strcmp("disk3",  name) == 0) return LED_DISK_3;
    if (strcmp("disk4",  name) == 0) return LED_DISK_4;
    return -1;
}

ssize_t led_sysfs_show(struct device* dev, struct device_attribute* attr, char* buffer)
{
    enum Led led = led_from_name(attr->attr.name);
    if ((int)led == -1)
        return 0;
    return sysfs_emit(buffer, "%d\n", led_get_mode(led));
}

ssize_t led_sysfs_store(struct device* dev, struct device_attribute* attr, const char* buffer, size_t count)
{
    enum Led led;
    enum Led_mode mode = -1;
    unsigned long flags;

    if (count == 0)
        return 0;

    led = led_from_name(attr->attr.name);
    if ((int)led == -1)
        return count;

    if (buffer[0] == '0')      mode = LED_MODE_OFF;
    else if (buffer[0] == '1') mode = LED_MODE_ON;
    else if (buffer[0] == '2') mode = LED_MODE_BLINK;

    if ((int)mode != -1) {
        spin_lock_irqsave(&ctx->lock, flags);
        led_set_mode(led, mode);
        spin_unlock_irqrestore(&ctx->lock, flags);
    }

    return count;
}

int led_sysfs_init(struct kobject* root)
{
    k_leds = kobject_create_and_add("leds", root);
    if (!k_leds)
        return -1;

    if (sysfs_create_file(k_leds, &led_backup_attr.attr) != 0) goto err_backup;
    if (sysfs_create_file(k_leds, &led_power_attr.attr)  != 0) goto err_power;
    if (sysfs_create_file(k_leds, &led_disk_0_attr.attr) != 0) goto err_d0;
    if (sysfs_create_file(k_leds, &led_disk_1_attr.attr) != 0) goto err_d1;
    if (sysfs_create_file(k_leds, &led_disk_2_attr.attr) != 0) goto err_d2;
    if (sysfs_create_file(k_leds, &led_disk_3_attr.attr) != 0) goto err_d3;

    return 0;

err_d3: sysfs_remove_file(k_leds, &led_disk_2_attr.attr);
err_d2: sysfs_remove_file(k_leds, &led_disk_1_attr.attr);
err_d1: sysfs_remove_file(k_leds, &led_disk_0_attr.attr);
err_d0: sysfs_remove_file(k_leds, &led_power_attr.attr);
err_power: sysfs_remove_file(k_leds, &led_backup_attr.attr);
err_backup:
    kobject_put(k_leds);
    k_leds = NULL;
    return -1;
}

void led_sysfs_exit(void)
{
    if (!k_leds)
        return;

    sysfs_remove_file(k_leds, &led_disk_0_attr.attr);
    sysfs_remove_file(k_leds, &led_disk_1_attr.attr);
    sysfs_remove_file(k_leds, &led_disk_2_attr.attr);
    sysfs_remove_file(k_leds, &led_disk_3_attr.attr);
    sysfs_remove_file(k_leds, &led_backup_attr.attr);
    sysfs_remove_file(k_leds, &led_power_attr.attr);
    kobject_put(k_leds);
    k_leds = NULL;
}
