#include <linux/kconfig.h>
#include <linux/compiler_types.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/pci.h>
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/ctype.h>

#include "context.h"
#include "lcd.h"
#include "led.h"
#include "buttons.h"
#include "config.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("fmor / psyrykh / ZimaOS-port");
MODULE_DESCRIPTION("Control LEDs, buttons and 16x2 LCD panel of Netgear ReadyNAS RN314");
MODULE_VERSION("1.1.0");

static struct Context ctx = {
    .mem_base = 0,
    .lock = __SPIN_LOCK_UNLOCKED(ctx.lock),
};

static int __init rn314_init(void)
{
    int r;

    ctx.lpc = pci_get_device(LPC_VENDOR_ID, LPC_DEVICE_ID, NULL);
    if (!ctx.lpc) {
        pr_err("%s: LPC device 8086:3a18 not found\n", THIS_MODULE->name);
        return -ENODEV;
    }

    r = pci_read_config_dword(ctx.lpc, LPC_GPIO_REGISTERS_IO_BASE_ADDR, &ctx.mem_base);
    if (r != 0) {
        pr_err("%s: failed to read LPC GPIO base address\n", THIS_MODULE->name);
        goto LBL_FAILED_PCI;
    }

    ctx.mem_base &= ~0x1U;
    if (ctx.mem_base == 0) {
        pr_err("%s: invalid LPC GPIO base address 0\n", THIS_MODULE->name);
        goto LBL_FAILED_PCI;
    }

    if (!request_region(ctx.mem_base, LPC_GPIO_REGISTERS_MEM_SIZE, THIS_MODULE->name)) {
        pr_err("%s: request_region(0x%x) failed\n", THIS_MODULE->name, ctx.mem_base);
        goto LBL_FAILED_PCI;
    }

    ctx.lpc_gpio_use_sel  = ctx.mem_base + LPC_GPIO_USE_SEL;
    ctx.lpc_gp_io_sel     = ctx.mem_base + LPC_GP_IO_SEL;
    ctx.lpc_gp_lvl        = ctx.mem_base + LPC_GP_LVL;
    ctx.lpc_gpo_blink     = ctx.mem_base + LPC_GPO_BLINK;
    ctx.lpc_gpi_inv       = ctx.mem_base + LPC_GPI_INV;
    ctx.lpc_gpio_use_sel2 = ctx.mem_base + LPC_GPIO_USE_SEL2;
    ctx.lpc_gp_io_sel2    = ctx.mem_base + LPC_GP_IO_SEL2;
    ctx.lpc_gp_lvl2       = ctx.mem_base + LPC_GP_LVL2;

    ctx.device = root_device_register(THIS_MODULE->name);
    if (IS_ERR_OR_NULL(ctx.device)) {
        ctx.device = NULL;
        goto LBL_FAILED_REGION;
    }

    r = lcd_init(&ctx);
    if (r != 0)
        goto LBL_FAILED_ROOT_DEV;

    r = led_init(&ctx);
    if (r != 0)
        goto LBL_FAILED_LCD;

    r = buttons_init(&ctx);
    if (r != 0)
        goto LBL_FAILED_LED;

    pr_info("%s: loaded successfully (GPIO base 0x%x)\n", THIS_MODULE->name, ctx.mem_base);
    return 0;

LBL_FAILED_LED:
    led_exit();
LBL_FAILED_LCD:
    lcd_exit();
LBL_FAILED_ROOT_DEV:
    root_device_unregister(ctx.device);
    ctx.device = NULL;
LBL_FAILED_REGION:
    release_region(ctx.mem_base, LPC_GPIO_REGISTERS_MEM_SIZE);
LBL_FAILED_PCI:
    pci_dev_put(ctx.lpc);
    ctx.lpc = NULL;
    return -ENODEV;
}

static void __exit rn314_exit(void)
{
    buttons_exit();
    led_exit();
    lcd_exit();

    if (ctx.device) {
        root_device_unregister(ctx.device);
        ctx.device = NULL;
    }

    if (ctx.mem_base) {
        release_region(ctx.mem_base, LPC_GPIO_REGISTERS_MEM_SIZE);
        ctx.mem_base = 0;
    }

    if (ctx.lpc) {
        pci_dev_put(ctx.lpc);
        ctx.lpc = NULL;
    }

    pr_info("%s: unloaded\n", THIS_MODULE->name);
}

module_init(rn314_init);
module_exit(rn314_exit);
