// nct6779_ahb.c - hwmon driver reading NCT6779D fans via AST2510 iLPC2AHB
// Build: make -C /lib/modules/$(uname -r)/build M=$(pwd) modules
// Load:  sudo insmod nct6779_ahb.ko

#include <linux/module.h>
#include <linux/hwmon.h>
#include <linux/hwmon-sysfs.h>
#include <linux/ioport.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>
#include <linux/jiffies.h>

#define DRVNAME "nct6779_ahb"

// AST2510 iLPC2AHB ports
#define AST_IDX    0x4e
#define AST_DAT    0x4f

// NCT6779D AHB sensor addresses (from BIOS disassembly)
#define AHB_FAN_STATUS  0x1e72150cUL
#define AHB_FAN_BASE    0x1e721510UL
#define AHB_FAN_STRIDE  24   // 0x18 bytes between fan registers

#define NUM_FANS        6
#define CACHE_TIME      HZ   // refresh every 1 second

static struct platform_device *pdev;

struct nct6779_ahb_data {
    struct mutex lock;
    unsigned long last_updated;
    bool valid;
    u32 fan_status;
    u32 fan_rpm[NUM_FANS];
};

// ----- AHB bridge access -----

static DEFINE_SPINLOCK(ahb_lock);

static u32 ahb_read32(u32 addr)
{
    unsigned long flags;
    u8 b3, b2, b1, b0, mode;
    u32 result;

    spin_lock_irqsave(&ahb_lock, flags);

    // Unlock AST2510 iLPC2AHB
    outb(0xa5, AST_IDX);
    outb(0xa5, AST_IDX);

    // Select LDN 0x0d (iLPC2AHB)
    outb(0x07, AST_IDX); outb(0x0d, AST_DAT);

    // Set read mode (clear bit 0 of reg 0xf8)
    outb(0xf8, AST_IDX);
    mode = inb(AST_DAT);
    outb(0xf8, AST_IDX);
    outb(mode & 0xfe, AST_DAT);

    // Write 32-bit AHB address to f0..f3
    outb(0xf0, AST_IDX); outb((addr >> 24) & 0xff, AST_DAT);
    outb(0xf1, AST_IDX); outb((addr >> 16) & 0xff, AST_DAT);
    outb(0xf2, AST_IDX); outb((addr >>  8) & 0xff, AST_DAT);
    outb(0xf3, AST_IDX); outb( addr        & 0xff, AST_DAT);

    // Trigger read
    outb(0xfe, AST_IDX);
    inb(AST_DAT);

    // Read result from f4..f7
    outb(0xf4, AST_IDX); b3 = inb(AST_DAT);
    outb(0xf5, AST_IDX); b2 = inb(AST_DAT);
    outb(0xf6, AST_IDX); b1 = inb(AST_DAT);
    outb(0xf7, AST_IDX); b0 = inb(AST_DAT);

    // Exit session
    outb(0xaa, AST_IDX);

    result = ((u32)b3 << 24) | ((u32)b2 << 16) | ((u32)b1 << 8) | b0;

    spin_unlock_irqrestore(&ahb_lock, flags);
    return result;
}

// ----- Data update -----

static void nct6779_ahb_update(struct nct6779_ahb_data *data)
{
    int i;
    u32 status, raw;

    mutex_lock(&data->lock);

    if (data->valid && time_before(jiffies, data->last_updated + CACHE_TIME))
        goto out;

    status = ahb_read32(AHB_FAN_STATUS);
    data->fan_status = status;

    for (i = 0; i < NUM_FANS; i++) {
        u32 bits = (status >> (i * 2)) & 0x3;
        if (bits & 1) {
            // Fan present and spinning — read count
            raw = ahb_read32(AHB_FAN_BASE + i * AHB_FAN_STRIDE);
            data->fan_rpm[i] = (raw < 0xf0000u) ? raw : 0;
        } else {
            data->fan_rpm[i] = 0;
        }
    }

    data->last_updated = jiffies;
    data->valid = true;

out:
    mutex_unlock(&data->lock);
}

// ----- hwmon sysfs -----

static umode_t nct6779_ahb_is_visible(const void *drvdata,
                                       enum hwmon_sensor_types type,
                                       u32 attr, int channel)
{
    if (type == hwmon_fan && attr == hwmon_fan_input)
        return 0444;
    if (type == hwmon_fan && attr == hwmon_fan_label)
        return 0444;
    return 0;
}

static int nct6779_ahb_read(struct device *dev,
                             enum hwmon_sensor_types type,
                             u32 attr, int channel, long *val)
{
    struct nct6779_ahb_data *data = dev_get_drvdata(dev);

    nct6779_ahb_update(data);

    if (type == hwmon_fan && attr == hwmon_fan_input) {
        *val = data->fan_rpm[channel];
        return 0;
    }
    return -EOPNOTSUPP;
}

static int nct6779_ahb_read_string(struct device *dev,
                                    enum hwmon_sensor_types type,
                                    u32 attr, int channel,
                                    const char **str)
{
    static const char * const labels[NUM_FANS] = {
        "fan1", "fan2", "fan3", "fan4", "fan5", "fan6"
    };
    if (type == hwmon_fan && attr == hwmon_fan_label) {
        *str = labels[channel];
        return 0;
    }
    return -EOPNOTSUPP;
}

static const struct hwmon_ops nct6779_ahb_ops = {
    .is_visible   = nct6779_ahb_is_visible,
    .read         = nct6779_ahb_read,
    .read_string  = nct6779_ahb_read_string,
};

static const u32 fan_config[] = {
    HWMON_F_INPUT | HWMON_F_LABEL,
    HWMON_F_INPUT | HWMON_F_LABEL,
    HWMON_F_INPUT | HWMON_F_LABEL,
    HWMON_F_INPUT | HWMON_F_LABEL,
    HWMON_F_INPUT | HWMON_F_LABEL,
    HWMON_F_INPUT | HWMON_F_LABEL,
    0
};

static const struct hwmon_channel_info fan_info = {
    .type   = hwmon_fan,
    .config = fan_config,
};

static const struct hwmon_channel_info * const channel_info[] = {
    &fan_info,
    NULL
};

static const struct hwmon_chip_info chip_info = {
    .ops  = &nct6779_ahb_ops,
    .info = channel_info,
};

// ----- Platform driver -----

static int nct6779_ahb_probe(struct platform_device *pdev)
{
    struct nct6779_ahb_data *data;
    struct device *hwmon_dev;

    // Reserve the AST2510 ports
    if (!request_region(AST_IDX, 2, DRVNAME)) {
        dev_err(&pdev->dev, "can't reserve ports 0x%x-0x%x\n",
                AST_IDX, AST_IDX + 1);
        return -EBUSY;
    }

    data = devm_kzalloc(&pdev->dev, sizeof(*data), GFP_KERNEL);
    if (!data) {
        release_region(AST_IDX, 2);
        return -ENOMEM;
    }

    mutex_init(&data->lock);

    hwmon_dev = devm_hwmon_device_register_with_info(
        &pdev->dev, DRVNAME, data, &chip_info, NULL);

    if (IS_ERR(hwmon_dev)) {
        release_region(AST_IDX, 2);
        return PTR_ERR(hwmon_dev);
    }

    platform_set_drvdata(pdev, data);
    dev_info(&pdev->dev, "NCT6779D fan monitor via AST2510 iLPC2AHB\n");
    return 0;
}

static void nct6779_ahb_remove(struct platform_device *pdev)
{
    release_region(AST_IDX, 2);
}

static struct platform_driver nct6779_ahb_driver = {
    .driver = {
        .name = DRVNAME,
    },
    .probe  = nct6779_ahb_probe,
    .remove = nct6779_ahb_remove,
};

static int __init nct6779_ahb_init(void)
{
    int err;

    err = platform_driver_register(&nct6779_ahb_driver);
    if (err)
        return err;

    pdev = platform_device_register_simple(DRVNAME, -1, NULL, 0);
    if (IS_ERR(pdev)) {
        platform_driver_unregister(&nct6779_ahb_driver);
        return PTR_ERR(pdev);
    }
    return 0;
}

static void __exit nct6779_ahb_exit(void)
{
    platform_device_unregister(pdev);
    platform_driver_unregister(&nct6779_ahb_driver);
}

module_init(nct6779_ahb_init);
module_exit(nct6779_ahb_exit);

MODULE_AUTHOR("Andrew Linden");
MODULE_DESCRIPTION("NCT6779D fan RPM via AST2510 iLPC2AHB bridge");
MODULE_LICENSE("GPL");
