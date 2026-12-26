#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/dmaengine.h>
#include <linux/dma-mapping.h>
#include <linux/completion.h>
#include <linux/ktime.h>
#include <linux/string.h>
#include <linux/jiffies.h>

static char *chan_name = "";
module_param(chan_name, charp, 0444);
static unsigned int buf_size = 4096;
module_param(buf_size, uint, 0444);
static unsigned int iterations = 200;
module_param(iterations, uint, 0444);

static bool kb5_filter(struct dma_chan *chan, void *param)
{
	const char *target = param;
	if (!target || !target[0])
		return true;
	return strcmp(dma_chan_name(chan), target) == 0;
}

static void kb5_dma_cb(void *param)
{
	complete((struct completion *)param);
}

static int run_one_xfer(struct dma_chan *chan, dma_addr_t dst, dma_addr_t src,
			size_t len, struct completion *done)
{
	struct dma_async_tx_descriptor *tx;
	dma_cookie_t cookie;

	reinit_completion(done);
	tx = dmaengine_prep_dma_memcpy(chan, dst, src, len,
				       DMA_CTRL_ACK | DMA_PREP_INTERRUPT);
	if (!tx)
		return -EIO;

	tx->callback = kb5_dma_cb;
	tx->callback_param = done;
	cookie = dmaengine_submit(tx);
	if (dma_submit_error(cookie))
		return -EIO;

	dma_async_issue_pending(chan);
	if (!wait_for_completion_timeout(done, msecs_to_jiffies(5000))) {
		dmaengine_terminate_sync(chan);
		return -ETIMEDOUT;
	}
	return 0;
}

static int __init kb5_init(void)
{
	dma_cap_mask_t mask;
	struct dma_chan *chan;
	struct device *dev;
	void *src_buf = NULL, *dst_buf = NULL;
	dma_addr_t src_dma = 0, dst_dma = 0;
	struct completion done;
	u64 t0, total_ns;
	unsigned int i;
	int ret = 0, verify_err = 0;

	dma_cap_zero(mask);
	dma_cap_set(DMA_MEMCPY, mask);

	chan = dma_request_channel(mask, kb5_filter, chan_name);
	if (!chan) {
		pr_err("KB5_ERR: Khong lay duoc kenh DMA '%s'\n", chan_name);
		return -ENODEV;
	}

	dev = chan->device->dev;
	src_buf = dma_alloc_coherent(dev, buf_size, &src_dma, GFP_KERNEL);
	dst_buf = dma_alloc_coherent(dev, buf_size, &dst_dma, GFP_KERNEL);
	if (!src_buf || !dst_buf) {
		pr_err("KB5_ERR: Cap phat DMA coherent %u B that bai\n", buf_size);
		ret = -ENOMEM;
		goto out_free;
	}

	init_completion(&done);
	memset(src_buf, 0xA5, buf_size);
	memset(dst_buf, 0x00, buf_size);

	/* 1 lan chay kiem tra toan ven du lieu */
	ret = run_one_xfer(chan, dst_dma, src_dma, buf_size, &done);
	if (ret) {
		pr_err("KB5_ERR: Loi truyen kiem tra (%d)\n", ret);
		goto out_free;
	}
	if (memcmp(src_buf, dst_buf, buf_size) != 0)
		verify_err = 1;

	/* Do hieu nang chinh thuc */
	t0 = ktime_get_ns();
	for (i = 0; i < iterations; i++) {
		ret = run_one_xfer(chan, dst_dma, src_dma, buf_size, &done);
		if (ret) {
			pr_err("KB5_ERR: Loi tai vong lap %u (%d)\n", i, ret);
			goto out_free;
		}
	}
	total_ns = ktime_get_ns() - t0;

	pr_info("KB5_RES:%s,%u,%u,%d,%llu\n",
		dma_chan_name(chan), buf_size, iterations, verify_err, total_ns);

out_free:
	if (dst_buf)
		dma_free_coherent(dev, buf_size, dst_buf, dst_dma);
	if (src_buf)
		dma_free_coherent(dev, buf_size, src_buf, src_dma);
	dma_release_channel(chan);
	return ret;
}

static void __exit kb5_exit(void)
{
}

module_init(kb5_init);
module_exit(kb5_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("BCM2711 DMA Memory-to-Memory Benchmark");
