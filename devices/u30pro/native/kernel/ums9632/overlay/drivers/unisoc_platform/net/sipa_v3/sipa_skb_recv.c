// SPDX-License-Identifier: GPL-2.0
/* Copyright 2021-2023 Unisoc(Shanghai)Technologies Co.Ltd
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/atomic.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/percpu-defs.h>
#include <linux/skbuff.h>
#include <linux/sched.h>
#include <linux/netdevice.h>
#include <uapi/linux/sched/types.h>
#include <soc/unisoc/sipa.h>

#include "sipa_dummy.h"
#include "sipa_hal.h"
#include "sipa_priv.h"

#define SIPA_MAX_ORDER		4
#define SIPA_PER_PAGE_CAPACITY	32
#define SIPA_RECV_BUF_LEN	2048
#define SIPA_POOL_DATA_LEN	(SKB_WITH_OVERHEAD(SIPA_RECV_BUF_LEN) - NET_SKB_PAD)
#define SIPA_RECV_RSVD_LEN	NET_SKB_PAD

static int sipa_init_recv_array(struct sipa_skb_receiver *receiver, u32 depth)
{
	int i;
	struct sipa_skb_array *skb_array;
	size_t size = sizeof(struct sipa_skb_dma_addr_pair);
	struct sipa_plat_drv_cfg *ipa = sipa_get_ctrl_pointer();

	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		skb_array = devm_kzalloc(ipa->dev,
					 sizeof(struct sipa_skb_array),
					 GFP_KERNEL);
		if (!skb_array)
			return -ENOMEM;

		skb_array->array = devm_kcalloc(ipa->dev, depth,
						size, GFP_KERNEL);
		if (!skb_array->array)
			return -ENOMEM;

		skb_array->rp = 0;
		skb_array->wp = 0;
		skb_array->depth = depth;
		atomic_set(&skb_array->need_fill_cnt, depth);

		receiver->fill_array[i] = skb_array;
		INIT_LIST_HEAD(&skb_array->mem_list);
	}

	return 0;
}

/* Gate the entire poll (including the final RP/debt update) and refill. */
bool sipa_rx_enter(struct sipa_skb_receiver *receiver, int chan)
{
	bool allowed;

	spin_lock_bh(&receiver->lock);
	allowed = !receiver->suspended && chan >= 0 &&
		  chan < SIPA_RECV_QUEUES_MAX && !receiver->fill_array[chan]->needs_reset;
	if (allowed)
		atomic_inc(&receiver->active);
	spin_unlock_bh(&receiver->lock);
	return allowed;
}

void sipa_rx_exit(struct sipa_skb_receiver *receiver)
{
	if (atomic_dec_and_test(&receiver->active))
		wake_up(&receiver->idle);
}

const char *sipa_rx_fault_name(enum sipa_rx_fault_reason reason)
{
	static const char * const names[] = {
		[SIPA_RX_FAULT_NONE] = "NONE",
		[SIPA_RX_FAULT_TX_NODE_NULL] = "TX_NODE_NULL",
		[SIPA_RX_FAULT_SW_RING_EMPTY] = "SW_RING_EMPTY",
		[SIPA_RX_FAULT_DMA_MISMATCH] = "DMA_MISMATCH",
		[SIPA_RX_FAULT_ZERO_SRC] = "ZERO_SRC",
		[SIPA_RX_FAULT_DEQUEUE_EMPTY] = "DEQUEUE_EMPTY",
		[SIPA_RX_FAULT_RX_SYNC_SHORT] = "RX_SYNC_SHORT",
		[SIPA_RX_FAULT_RX_WP_FAILED] = "RX_WP_FAILED",
		[SIPA_RX_FAULT_TX_RP_FAILED] = "TX_RP_FAILED",
		[SIPA_RX_FAULT_REBUILD_INVALID] = "REBUILD_INVALID",
		[SIPA_RX_FAULT_STOP_CLEAR_FAILED] = "STOP_CLEAR_FAILED",
		[SIPA_RX_FAULT_STOP_ROLLBACK_FAILED] = "STOP_ROLLBACK_FAILED",
	};

	return names[reason];
}

/* Caller holds enable_lock and has checked enable_cnt. */
void sipa_rx_read_hw(struct sipa_plat_drv_cfg *ipa, u32 id, struct sipa_rx_hw *hw)
{
	ipa->fifo_ops.get_rx_ptr(id, ipa->cmn_fifo_cfg, &hw->rx_wp, &hw->rx_rp);
	ipa->fifo_ops.get_tx_ptr(id, ipa->cmn_fifo_cfg, &hw->tx_wp, &hw->tx_rp);
	sipa_hal_get_cmn_fifo_filled_depth(ipa->dev, id, &hw->rx_filled, &hw->tx_filled);
}

/* A sibling can advance concurrently. Only sample the numeric DMA address. */
static u64 sipa_rx_head_dma(struct sipa_skb_array *q)
{
	u32 rp = READ_ONCE(q->rp);

	if (rp == smp_load_acquire(&q->wp))
		return 0;
	return READ_ONCE(q->array[rp & (q->depth - 1)].dma_addr);
}

/* Keep outstanding mappings pinned until a verified FIFO rebuild. */
static bool sipa_rx_fault_locked(struct sipa_skb_receiver *receiver, u32 chan,
				 enum sipa_rx_fault_reason reason, u32 index,
				 int err_code, const struct sipa_node_desc_tag *node,
				 struct sipa_rx_snapshot *out)
{
	struct sipa_plat_drv_cfg *ipa = sipa_get_ctrl_pointer();
	struct sipa_skb_array *q = receiver->fill_array[chan];
	struct sipa_rx_snapshot *f = &q->fault;
	u32 id = receiver->ep->recv_fifo.idx + chan;
	unsigned long flags;

	smp_store_release(&q->needs_reset, true);
	if (f->reason != SIPA_RX_FAULT_NONE)
		return false;

	f->queue = chan;
	f->fifo_id = id;
	f->reason = reason;
	f->index = index;
	f->err_code = err_code;
	f->expected_dma = sipa_rx_head_dma(q);
	if ((chan ^ 1) < SIPA_RECV_QUEUES_MAX)
		f->other_expected_dma = sipa_rx_head_dma(receiver->fill_array[chan ^ 1]);
	if (node) {
		f->observed_dma = node->address;
		f->src = node->src;
		f->length = node->length;
		f->node_error = node->err_code;
	}
	f->rp = READ_ONCE(q->rp);
	f->wp = READ_ONCE(q->wp);
	f->depth = q->depth;
	f->need_fill_cnt = atomic_read(&q->need_fill_cnt);
	f->rx_wr = READ_ONCE(ipa->cmn_fifo_cfg[id].rx_fifo.wr);
	f->tx_rd = READ_ONCE(ipa->cmn_fifo_cfg[id].tx_fifo.rd);
	f->suspended = receiver->suspended;
	f->active = atomic_read(&receiver->active);
	f->suspend_stage = READ_ONCE(ipa->suspend_stage);
	f->power_flag = READ_ONCE(ipa->power_flag);
	spin_lock_irqsave(&ipa->enable_lock, flags);
	f->enable_cnt = ipa->enable_cnt;
	if (f->enable_cnt) {
		sipa_rx_read_hw(ipa, id, &f->hw);
		f->stop_ret = sipa_hal_cmn_fifo_stop_recv(receiver->dev, id, true);
	}
	spin_unlock_irqrestore(&ipa->enable_lock, flags);
	*out = *f;
	return true;
}

static void sipa_rx_report(struct device *dev, const struct sipa_rx_snapshot *f)
{
	dev_err(dev, "RX queue %u requires FIFO reset fifo_id=%u reason=%s index=%u err=%d expected=%#llx observed=%#llx other=%#llx src=%u len=%u node_err=%u rp=%u wp=%u depth=%u debt=%d sw_rx_wr=%u sw_tx_rd=%u suspended=%d active=%d stage=%#x enable_cnt=%u power=%d hw_rx_wp=%u hw_rx_rp=%u hw_tx_wp=%u hw_tx_rp=%u rx_filled=%u tx_filled=%u\n",
		f->queue, f->fifo_id, sipa_rx_fault_name(f->reason), f->index,
		f->err_code, f->expected_dma, f->observed_dma, f->other_expected_dma,
		f->src, f->length, f->node_error, f->rp, f->wp, f->depth,
		f->need_fill_cnt, f->rx_wr, f->tx_rd, f->suspended, f->active,
		f->suspend_stage, f->enable_cnt, f->power_flag, f->hw.rx_wp,
		f->hw.rx_rp, f->hw.tx_wp, f->hw.tx_rp, f->hw.rx_filled, f->hw.tx_filled);
	if (f->stop_ret)
		dev_err(dev, "failed to stop RX queue %u: %d\n", f->queue, f->stop_ret);
}

void sipa_rx_fault(struct sipa_skb_receiver *receiver, u32 chan,
		   enum sipa_rx_fault_reason reason, u32 index, int err_code,
		   const struct sipa_node_desc_tag *node)
{
	struct sipa_rx_snapshot fault;
	bool report;

	spin_lock_bh(&receiver->lock);
	report = sipa_rx_fault_locked(receiver, chan, reason, index, err_code, node, &fault);
	spin_unlock_bh(&receiver->lock);
	if (report)
		sipa_rx_report(receiver->dev, &fault);
}

static int sipa_commit_rx(struct sipa_skb_receiver *receiver, u32 chan, u32 count,
			  bool rebuild)
{
	struct sipa_skb_array *q = receiver->fill_array[chan];
	enum sipa_cmn_fifo_index id = receiver->ep->recv_fifo.idx + chan;
	struct sipa_rx_snapshot fault;
	bool report = false;
	int ret;

	if (!count)
		return 0;

	spin_lock_bh(&receiver->lock);
	if (q->needs_reset && !rebuild) {
		ret = -EIO;
		goto out;
	}
	ret = sipa_hal_sync_node_to_rx_fifo(receiver->dev, id, count);
	if (ret != (int)count) {
		report = sipa_rx_fault_locked(receiver, chan, SIPA_RX_FAULT_RX_SYNC_SHORT,
					      count, ret, NULL, &fault);
		ret = -EIO;
		goto out;
	}
	ret = sipa_hal_add_rx_fifo_wptr(receiver->dev, id, count);
	if (ret) {
		report = sipa_rx_fault_locked(receiver, chan, SIPA_RX_FAULT_RX_WP_FAILED,
					      count, ret, NULL, &fault);
		goto out;
	}
	atomic_sub(count, &q->need_fill_cnt);
	if (rebuild) {
		q->rp = 0;
		q->wp = count;
		memset(&q->fault, 0, sizeof(q->fault));
		smp_store_release(&q->needs_reset, false);
	}
out:
	spin_unlock_bh(&receiver->lock);
	if (report)
		sipa_rx_report(receiver->dev, &fault);
	return ret;
}

static int sipa_put_recv_array_node(struct sipa_skb_array *p,
				    struct sk_buff *skb,
				    dma_addr_t dma_addr, bool need_unmap)
{
	u32 pos;

	if ((p->wp - smp_load_acquire(&p->rp)) >= p->depth)
		return -1;

	pos = p->wp & (p->depth - 1);
	p->array[pos].skb = skb;
	p->array[pos].dma_addr = dma_addr;
	p->array[pos].need_unmap = need_unmap;
	smp_store_release(&p->wp, p->wp + 1);
	return 0;
}

static int sipa_get_recv_array_node(struct sipa_skb_array *p,
				    struct sk_buff **skb, dma_addr_t *dma_addr,
				    bool *need_unmap)
{
	u32 pos;

	if (p->rp == smp_load_acquire(&p->wp))
		return -1;

	pos = p->rp & (p->depth - 1);
	*skb = p->array[pos].skb;
	*dma_addr = p->array[pos].dma_addr;
	*need_unmap = p->array[pos].need_unmap;
	smp_store_release(&p->rp, p->rp + 1);
	return 0;
}

static int sipa_alloc_mem(struct sipa_skb_receiver *receiver, u32 chan, u32 order)
{
	struct sipa_recv_mem_list *mem;
	struct page *page;

	page = dev_alloc_pages(order);
	if (!page)
		return -ENOMEM;
	mem = devm_kzalloc(receiver->dev, sizeof(*mem), GFP_KERNEL);
	if (!mem) {
		__free_pages(page, order);
		return -ENOMEM;
	}

	mem->size = PAGE_SIZE << order;
	mem->virt = page_to_virt(page);
	mem->page = page;
	mem->dma_addr = dma_map_single(receiver->dev, mem->virt, mem->size,
				       DMA_BIDIRECTIONAL);
	if (dma_mapping_error(receiver->dev, mem->dma_addr)) {
		devm_kfree(receiver->dev, mem);
		__free_pages(page, order);
		return -EIO;
	}

	list_add_tail(&mem->list, &receiver->fill_array[chan]->mem_list);
	return 0;
}

/* Pooled pages contain both received data and CPU-written skb_shared_info.
 * Keep that metadata coherent too, on first use and every page reuse. */
static struct sk_buff *sipa_build_rx_skb(struct sipa_skb_receiver *receiver,
				       struct sipa_recv_mem_list *mem, u32 offset)
{
	struct sk_buff *skb;

	dma_sync_single_range_for_cpu(receiver->dev, mem->dma_addr, offset,
				      SIPA_RECV_BUF_LEN, DMA_BIDIRECTIONAL);
	skb = build_skb(mem->virt + offset, SIPA_RECV_BUF_LEN);
	if (skb)
		page_ref_inc(mem->page);
	return skb;
}

static void sipa_set_rx_desc(struct sipa_node_desc_tag *item, dma_addr_t addr,
			     bool heap)
{
	memset(item, 0, sizeof(*item));
	item->address = addr;
	item->offset = NET_SKB_PAD;
	item->length = heap ? SIPA_RECV_BUF_LEN - NET_SKB_PAD : SIPA_POOL_DATA_LEN;
}

/* Initial fill, normal batches and suspend tails use identical fragments. */
static int sipa_pool_node(struct sipa_skb_receiver *receiver, u32 chan,
			  struct sipa_recv_mem_list *mem, u32 offset, u32 index)
{
	enum sipa_cmn_fifo_index id = receiver->ep->recv_fifo.idx + chan;
	struct sipa_node_desc_tag *item;
	dma_addr_t addr = mem->dma_addr + offset;
	struct sk_buff *skb;

	item = sipa_hal_get_rx_node_wptr(receiver->dev, id, index);
	if (!item)
		return -EIO;

	skb = sipa_build_rx_skb(receiver, mem, offset);
	if (!skb)
		return -ENOMEM;
	if (sipa_put_recv_array_node(receiver->fill_array[chan], skb, addr, false)) {
		dev_kfree_skb_any(skb);
		return -ENOSPC;
	}
	dma_sync_single_range_for_device(receiver->dev, mem->dma_addr, offset,
					 SIPA_RECV_BUF_LEN, DMA_BIDIRECTIONAL);
	sipa_set_rx_desc(item, addr, false);
	return 0;
}

static int sipa_prepare_free_node(struct sipa_skb_receiver *receiver, u32 chan,
				  u32 *filled)
{
	struct sipa_skb_array *q = receiver->fill_array[chan];
	struct sipa_recv_mem_list *mem;
	u32 offset;
	int ret;

	*filled = 0;
	list_for_each_entry(mem, &q->mem_list, list) {
		for (offset = 0; offset < mem->size; offset += SIPA_RECV_BUF_LEN) {
			ret = sipa_pool_node(receiver, chan, mem, offset, *filled);
			if (ret)
				return ret;
			if (++*filled == q->depth)
				return 0;
		}
	}
	return -ENOMEM;
}

static int sipa_prepare_free_node_init(struct sipa_skb_receiver *receiver)
{
	u32 i, order, filled;
	size_t size;
	int ret;

	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		struct sipa_skb_array *q = receiver->fill_array[i];

		size = (size_t)q->depth * SIPA_RECV_BUF_LEN;
		while (size) {
			order = min_t(u32, get_order(size), SIPA_MAX_ORDER);
			ret = sipa_alloc_mem(receiver, i, order);
			if (ret)
				return ret;
			size -= min_t(size_t, size, PAGE_SIZE << order);
		}
		ret = sipa_prepare_free_node(receiver, i, &filled);
		if (ret || filled != q->depth) {
			dev_err(receiver->dev, "RX %u prepared %u/%u buffers\n",
				i, filled, q->depth);
			return ret ?: -ENOMEM;
		}
	}
	return 0;
}

/* Probe failures occur before the first WP publication. */
void sipa_destroy_skb_receiver(struct sipa_skb_receiver *receiver)
{
	struct sipa_recv_mem_list *mem, *tmp;
	struct sk_buff *skb;
	dma_addr_t addr;
	bool unmap;
	int i;

	if (receiver->fill_recv_thread)
		kthread_stop(receiver->fill_recv_thread);
	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		struct sipa_skb_array *q = receiver->fill_array[i];

		if (!q)
			break;
		while (!sipa_get_recv_array_node(q, &skb, &addr, &unmap)) {
			if (unmap)
				dma_unmap_single(receiver->dev, addr, SIPA_RECV_BUF_LEN,
						 DMA_FROM_DEVICE);
			else
				dma_sync_single_for_cpu(receiver->dev, addr,
							SIPA_RECV_BUF_LEN, DMA_BIDIRECTIONAL);
			dev_kfree_skb_any(skb);
		}
		list_for_each_entry_safe(mem, tmp, &q->mem_list, list) {
			list_del(&mem->list);
			dma_unmap_single(receiver->dev, mem->dma_addr, mem->size,
					 DMA_BIDIRECTIONAL);
			put_page(mem->page);
		}
	}
}

static int sipa_fill_remaining_node(struct sipa_skb_receiver *receiver,
				    u32 cnt, u32 chan)
{
	struct sipa_skb_array *q = receiver->fill_array[chan];
	struct sipa_recv_mem_list *mem;
	u32 i;
	int ret;

	list_for_each_entry(mem, &q->mem_list, list) {
		if (page_ref_count(mem->page) != 1)
			continue;

		cnt = min_t(u32, cnt, mem->size / SIPA_RECV_BUF_LEN);
		for (i = 0; i < cnt; i++)
			if (sipa_pool_node(receiver, chan, mem, i * SIPA_RECV_BUF_LEN, i))
				break;

		list_move_tail(&mem->list, &q->mem_list);
		ret = sipa_commit_rx(receiver, chan, i, false);
		if (ret)
			return ret;
		return i == cnt ? 0 : -ENOMEM;
	}
	return -ENOMEM;
}

static int sipa_fill_free_fifo_node(struct sipa_skb_receiver *receiver,
				     u32 chan, u32 cnt)
{
	int ret;

	while (cnt--) {
		ret = sipa_fill_remaining_node(receiver, SIPA_PER_PAGE_CAPACITY, chan);
		if (ret)
			return ret;
	}
	return 0;
}

static int sipa_fill_free_node_by_alloc_skb(struct sipa_skb_receiver *receiver,
					    u32 chan)
{
	struct sk_buff *skb;
	dma_addr_t dma_addr;
	u32 j, success_cnt = 0;
	int ret;
	struct sipa_node_desc_tag *item = NULL;
	struct sipa_skb_array *fill_array = receiver->fill_array[chan];
	enum sipa_cmn_fifo_index id = receiver->ep->recv_fifo.idx + chan;
	u32 need_fill_cnt = atomic_read(&fill_array->need_fill_cnt);

	receiver->alloc_skb_cnt++;

	for (j = 0; j < need_fill_cnt; j++) {
		skb = __dev_alloc_skb(SIPA_RECV_BUF_LEN - NET_SKB_PAD,
				      GFP_KERNEL | GFP_NOWAIT);
		if (skb) {
			dma_addr = dma_map_single(receiver->dev,
						  skb->head,
						  SIPA_RECV_BUF_LEN,
						  DMA_FROM_DEVICE);
			if (dma_mapping_error(receiver->dev, dma_addr)) {
				dev_err(receiver->dev,
					"prepare free node dma map err\n");
				dev_kfree_skb_any(skb);
				break;
			}
		} else {
			dev_err(receiver->dev,
				"fill node by alloc skb fail\n");
			break;
		}

		item = sipa_hal_get_rx_node_wptr(receiver->dev,
						 id, success_cnt);
		if (!item) {
			dev_err(receiver->dev, "item is null\n");
			dma_unmap_single(receiver->dev, dma_addr,
					 SIPA_RECV_BUF_LEN, DMA_FROM_DEVICE);
			dev_kfree_skb_any(skb);
			break;
		}

		if (sipa_put_recv_array_node(fill_array, skb, dma_addr, true)) {
			dma_unmap_single(receiver->dev, dma_addr,
					 SIPA_RECV_BUF_LEN, DMA_FROM_DEVICE);
			dev_kfree_skb_any(skb);
			break;
		}

		sipa_set_rx_desc(item, dma_addr, true);
		if (++success_cnt == SIPA_PER_PAGE_CAPACITY) {
			ret = sipa_commit_rx(receiver, chan, success_cnt, false);
			if (ret)
				return ret;
			success_cnt = 0;
		}
	}

	ret = sipa_commit_rx(receiver, chan, success_cnt, false);
	if (ret)
		return ret;

	/* RX can add work while this snapshot is being replenished. */
	return j == need_fill_cnt ? 0 : -ENOMEM;
}

static int sipa_fill_free_fifo(struct sipa_skb_receiver *receiver,
			       u32 chan, u32 cnt)
{
	struct sipa_skb_array *fill_array = receiver->fill_array[chan];
	int pending, ret;

	if (!sipa_rx_enter(receiver, chan))
		return -EBUSY;

	ret = sipa_fill_free_fifo_node(receiver, chan, cnt);
	if (ret && ret != -ENOMEM)
		goto out;
	pending = atomic_read(&fill_array->need_fill_cnt);
	ret = 0;
	if (pending >= SIPA_PER_PAGE_CAPACITY) {
		ret = sipa_fill_free_node_by_alloc_skb(receiver, chan);
		if (ret)
			dev_err_ratelimited(receiver->dev,
				"RX chan %u refill failed, pending %d: %d\n", chan,
				atomic_read(&fill_array->need_fill_cnt), ret);
		else if (pending > 1024)
			dev_warn_ratelimited(receiver->dev,
				"RX chan %u replenished via skb fallback (pending %d)\n",
				chan, pending);
	}
out:
	sipa_rx_exit(receiver);
	return ret;
}

static int sipa_fill_all_free_fifo(void)
{
	int i, cnt, ret = 0;
	struct sipa_plat_drv_cfg *ipa = sipa_get_ctrl_pointer();
	struct sipa_skb_receiver *receiver = ipa->receiver;

	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		cnt = atomic_read(&receiver->fill_array[i]->need_fill_cnt) /
				  SIPA_PER_PAGE_CAPACITY;
		if (cnt && !smp_load_acquire(&receiver->fill_array[i]->needs_reset) &&
		    sipa_fill_free_fifo(receiver, i, cnt))
			ret = -EAGAIN;
	}

	return ret;
}

static bool sipa_check_need_fill_cnt(struct sipa_skb_receiver *receiver)
{
	int i;

	if (smp_load_acquire(&receiver->suspended))
		return false;
	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		struct sipa_skb_array *q = receiver->fill_array[i];

		if (!smp_load_acquire(&q->needs_reset) &&
		    atomic_read(&q->need_fill_cnt) >= SIPA_PER_PAGE_CAPACITY)
			return true;
	}
	return false;
}

void sipa_recv_wake_up(void)
{
	struct sipa_skb_receiver *receiver = sipa_get_ctrl_pointer()->receiver;

	if (sipa_check_need_fill_cnt(receiver))
		wake_up(&receiver->fill_recv_waitq);
}
EXPORT_SYMBOL_GPL(sipa_recv_wake_up);

/* Called only after this FIFO's hardware pointers have been reset to zero.
 * Software slot N and descriptor N advance together, even across wrap.
 */
int sipa_init_free_fifo(struct sipa_skb_receiver *receiver, u32 depth,
			enum sipa_cmn_fifo_index id)
{
	int chan = id - SIPA_FIFO_MAP0_OUT;
	struct sipa_skb_array *q;
	struct sipa_node_desc_tag *item;
	u32 i = 0, filled;

	if (!receiver || chan < 0 || chan >= SIPA_RECV_QUEUES_MAX)
		return -EINVAL;
	if (!smp_load_acquire(&receiver->suspended) ||
	    atomic_read_acquire(&receiver->active))
		return -EBUSY;

	q = receiver->fill_array[chan];
	filled = q->wp - q->rp;
	/* The reset FIFO owns no buffers until the commit succeeds. */
	atomic_set(&q->need_fill_cnt, q->depth);
	if (!depth || depth != q->depth || filled != depth)
		goto fault;

	for (i = 0; i < filled; i++) {
		item = sipa_hal_get_rx_node_wptr(receiver->dev, id, i);
		if (!item || !q->array[i].skb)
			goto fault;
		sipa_set_rx_desc(item, q->array[i].dma_addr, q->array[i].need_unmap);
	}

	return sipa_commit_rx(receiver, chan, filled, true);
fault:
	sipa_rx_fault(receiver, chan, SIPA_RX_FAULT_REBUILD_INVALID, i, -EIO, NULL);
	return -EIO;
}

static void sipa_receiver_notify_cb(void *priv, enum sipa_hal_evt_type evt,
				    unsigned long data, int irq)
{
	struct sipa_plat_drv_cfg *ipa = sipa_get_ctrl_pointer();
	struct sipa_skb_receiver *receiver = (struct sipa_skb_receiver *)priv;

	if (evt & SIPA_RECV_WARN_EVT) {
		if (net_ratelimit())
			dev_err(receiver->dev,
				"sipa maybe poor resources evt = 0x%x\n", evt);
		receiver->tx_danger_cnt++;
	}

	sipa_dummy_recv_trigger(irq - ipa->multi_intr[0]);
}

/* Verify ownership before removing the software entry. */
static enum sipa_rx_fault_reason
sipa_rx_matches(struct sipa_skb_receiver *receiver,
		struct sipa_skb_array *q, struct sipa_node_desc_tag *node,
		enum sipa_cmn_fifo_index id)
{
	dma_addr_t addr;
	int retry = 10;

	if (!node)
		return SIPA_RX_FAULT_TX_NODE_NULL;
	if (q->rp == smp_load_acquire(&q->wp))
		return SIPA_RX_FAULT_SW_RING_EMPTY;
	addr = q->array[q->rp & (q->depth - 1)].dma_addr;
	while ((addr != node->address || !node->src) && --retry)
		sipa_hal_sync_node_from_tx_fifo(receiver->dev, id, -1);

	if (retry)
		return SIPA_RX_FAULT_NONE;
	return addr != node->address ? SIPA_RX_FAULT_DMA_MISMATCH : SIPA_RX_FAULT_ZERO_SRC;
}

struct sk_buff *sipa_recv_skb(struct sipa_skb_receiver *receiver,
			      int *netid, u32 *src_id, u32 *dst_id,
			      u32 index, int fifoid)
{
	dma_addr_t addr;
	enum sipa_rx_fault_reason reason;
	bool need_unmap = false;
	int ret;
	enum sipa_cmn_fifo_index id;
	struct sk_buff *recv_skb = NULL;
	struct sipa_node_desc_tag *node = NULL;
	struct sipa_plat_drv_cfg *ipa = sipa_get_ctrl_pointer();
	struct sipa_skb_array *fill_array;

	if (fifoid < 0 || fifoid >= SIPA_RECV_QUEUES_MAX ||
	    smp_load_acquire(&receiver->suspended))
		return NULL;
	fill_array = receiver->fill_array[fifoid];
	if (smp_load_acquire(&fill_array->needs_reset))
		return NULL;

	if (ipa->dev->pm_domain) {
		if (time_after(jiffies + msecs_to_jiffies(50),
			       ipa->dev->power.wakeup->timer.expires)) {
			pm_wakeup_dev_event(ipa->dev, 500, true);
		}
	}

	id = receiver->ep->recv_fifo.idx + fifoid;
	if (sipa_hal_get_tx_fifo_empty_status(receiver->dev, id))
		return NULL;

	node = sipa_hal_get_tx_node_rptr(receiver->dev, id, index);
	reason = sipa_rx_matches(receiver, fill_array, node, id);
	if (reason != SIPA_RX_FAULT_NONE) {
		sipa_rx_fault(receiver, fifoid, reason, index, -EIO, node);
		return NULL;
	}

	ret = sipa_get_recv_array_node(fill_array, &recv_skb, &addr, &need_unmap);
	if (ret) {
		sipa_rx_fault(receiver, fifoid, SIPA_RX_FAULT_DEQUEUE_EMPTY, index, ret, node);
		return NULL;
	}

	if (need_unmap) {
		dma_unmap_single(receiver->dev, addr,
				 SIPA_RECV_BUF_LEN,
				 DMA_FROM_DEVICE);
	} else {
		dma_sync_single_range_for_cpu(receiver->dev, addr,
					      0,
					      SIPA_RECV_BUF_LEN,
					      DMA_BIDIRECTIONAL);
	}
	if (!need_unmap)
		skb_reserve(recv_skb, NET_SKB_PAD);
	if (node->length > SIPA_RECV_BUF_LEN - NET_SKB_PAD ||
	    node->length > skb_tailroom(recv_skb))
		goto recv_err;

	*netid = node->net_id;
	*src_id = node->src;
	*dst_id = node->dst;

	if (node->checksum == 0xffff)
		recv_skb->ip_summed = CHECKSUM_UNNECESSARY;
	else
		recv_skb->ip_summed = CHECKSUM_NONE;

	skb_put(recv_skb, node->length);

	return recv_skb;

recv_err:
	dev_kfree_skb_any(recv_skb);
	ret = sipa_hal_add_tx_fifo_rptr(receiver->dev, id, 1);
	if (ret)
		sipa_rx_fault(receiver, fifoid, SIPA_RX_FAULT_TX_RP_FAILED, index, ret, node);
	else
		atomic_inc(&fill_array->need_fill_cnt);
	return NULL;
}

static int sipa_fill_recv_thread(void *data)
{
	struct sipa_skb_receiver *receiver = (struct sipa_skb_receiver *)data;
	struct sched_param param = {.sched_priority = 90};

	sched_setscheduler(current, SCHED_RR, &param);

	while (!kthread_should_stop()) {
		wait_event_interruptible(receiver->fill_recv_waitq,
					 kthread_should_stop() ||
					 sipa_check_need_fill_cnt(receiver));
		if (kthread_should_stop())
			break;

		if (sipa_fill_all_free_fifo())
			usleep_range(1000, 2000);
	}

	return 0;
}

static void sipa_rx_unblock(struct sipa_skb_receiver *receiver)
{
	int i;

	spin_lock_bh(&receiver->lock);
	smp_store_release(&receiver->suspended, false);
	spin_unlock_bh(&receiver->lock);
	wake_up(&receiver->fill_recv_waitq);

	/* A poll may have completed while admission was closed. */
	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++)
		if (!smp_load_acquire(&receiver->fill_array[i]->needs_reset) &&
		    !sipa_hal_get_tx_fifo_empty_status(receiver->dev,
						       receiver->ep->recv_fifo.idx + i))
			sipa_dummy_recv_rekick(i);
}

int sipa_receiver_prepare_suspend(struct sipa_skb_receiver *receiver)
{
	enum sipa_cmn_fifo_index base = receiver->ep->recv_fifo.idx;
	int i, cnt, ret;

	spin_lock_bh(&receiver->lock);
	smp_store_release(&receiver->suspended, true);
	spin_unlock_bh(&receiver->lock);
	wait_event(receiver->idle, !atomic_read_acquire(&receiver->active));

	/*
	 * Never assert STOP_RECV on AP MAP queues during idle suspend: on
	 * Unisoc R3P0 hardware (F50 Pro Trial 1/2), STOP_RECV=1 flushes ~31-32
	 * prefetched free descriptors back into tx_fifo with original DMA
	 * address/length (1664) and src=0, tripping ZERO_SRC on resume/rekick.
	 * Closing admission, draining active work, refilling tail debt, and
	 * rechecking emptiness matches the vendor suspend contract cleanly.
	 */
	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		struct sipa_skb_array *q = receiver->fill_array[i];

		if (smp_load_acquire(&q->needs_reset) ||
		    atomic_read(&q->need_fill_cnt) >= SIPA_PER_PAGE_CAPACITY ||
		    !sipa_hal_get_tx_fifo_empty_status(receiver->dev, base + i))
			goto busy;
	}

	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		cnt = atomic_read(&receiver->fill_array[i]->need_fill_cnt);
		if (cnt >= SIPA_PER_PAGE_CAPACITY)
			goto busy;
		if (cnt > 0) {
			ret = sipa_fill_remaining_node(receiver, cnt, i);
			if (ret == -ENOMEM)
				ret = sipa_fill_free_node_by_alloc_skb(receiver, i);
			if (ret)
				goto busy;
		}
	}

	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		struct sipa_skb_array *q = receiver->fill_array[i];

		if (smp_load_acquire(&q->needs_reset) || atomic_read(&q->need_fill_cnt) ||
		    q->wp - q->rp != q->depth ||
		    !sipa_hal_get_tx_fifo_empty_status(receiver->dev, base + i))
			goto busy;
	}
	return 0;

busy:
	sipa_rx_unblock(receiver);
	return -EAGAIN;
}

bool sipa_receiver_faulted(struct sipa_skb_receiver *receiver)
{
	int i;

	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++)
		if (smp_load_acquire(&receiver->fill_array[i]->needs_reset))
			return true;
	return false;
}

int sipa_receiver_prepare_resume(struct sipa_skb_receiver *receiver)
{
	enum sipa_cmn_fifo_index base = receiver->ep->recv_fifo.idx;
	int i, ret;

	if (sipa_receiver_faulted(receiver))
		return -EIO;
	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++)
		if (atomic_read(&receiver->fill_array[i]->need_fill_cnt))
			return -EIO;

	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		ret = sipa_hal_cmn_fifo_stop_recv(receiver->dev, base + i, false);
		if (ret)
			return ret;
	}

	sipa_rx_unblock(receiver);
	wake_up_process(receiver->fill_recv_thread);
	return 0;
}

static int sipa_receiver_init(struct sipa_skb_receiver *receiver)
{
	int i, ret;
	struct sipa_comm_fifo_params attr = {};

	/* timeout = 1 / ipa_sys_clk * 1024 * value */
	attr.tx_intr_delay_us = 0x64;
	attr.tx_intr_threshold = 0x30;
	attr.flowctrl_in_tx_full = true;
	attr.flow_ctrl_cfg = flow_ctrl_rx_empty;
	attr.flow_ctrl_irq_mode = enter_exit_flow_ctrl;
	attr.rx_enter_flowctrl_watermark =
		receiver->ep->recv_fifo.rx_fifo.fifo_depth / 2;
	attr.rx_leave_flowctrl_watermark =
		receiver->ep->recv_fifo.rx_fifo.fifo_depth * 5 / 8;
	attr.tx_enter_flowctrl_watermark = 0;
	attr.tx_leave_flowctrl_watermark = 0;

	dev_info(receiver->dev,
		 "ep_id = %d fifo_id = %d rx_fifo depth = 0x%x queues = %d\n",
		 receiver->ep->id,
		 receiver->ep->recv_fifo.idx,
		 receiver->ep->recv_fifo.rx_fifo.fifo_depth,
		 SIPA_RECV_QUEUES_MAX);
	/* Probe runs with IPA powered down. Defer MMIO until first resume. */
	for (i = 0; i < SIPA_RECV_QUEUES_MAX; i++) {
		ret = sipa_backup_open_fifo_params(receiver->dev,
						   receiver->ep->recv_fifo.idx + i,
						   &attr, NULL, false,
						   sipa_receiver_notify_cb, receiver);
		if (ret)
			return ret;
	}

	return sipa_prepare_free_node_init(receiver);
}

int sipa_create_skb_receiver(struct sipa_plat_drv_cfg *ipa,
			     struct sipa_endpoint *ep,
			     struct sipa_skb_receiver **receiver_pp)
{
	struct sipa_skb_receiver *receiver;
	u32 depth = ep->recv_fifo.rx_fifo.fifo_depth;
	int ret;

	if (!is_power_of_2(depth) || depth > U16_MAX || !SIPA_RECV_QUEUES_MAX ||
	    SIPA_RECV_QUEUES_MAX > SIPA_RECV_CMN_FIFO_NUM)
		return -EINVAL;

	dev_info(ipa->dev, "ep->id = %d start\n", ep->id);
	receiver = devm_kzalloc(ipa->dev,
				sizeof(struct sipa_skb_receiver), GFP_KERNEL);
	if (!receiver)
		return -ENOMEM;

	receiver->dev = ipa->dev;
	receiver->ep = ep;
	receiver->rsvd = SIPA_RECV_RSVD_LEN;

	ret = sipa_init_recv_array(receiver, depth);
	if (ret)
		return ret;

	spin_lock_init(&receiver->lock);
	init_waitqueue_head(&receiver->idle);
	init_waitqueue_head(&receiver->fill_recv_waitq);
	receiver->suspended = true;
	ret = sipa_receiver_init(receiver);
	if (ret)
		goto destroy;

	receiver->fill_recv_thread = kthread_create(sipa_fill_recv_thread,
						    receiver,
						    "sipa-fill-recv-%d",
						    ep->id);
	if (IS_ERR(receiver->fill_recv_thread)) {
		dev_err(receiver->dev,
			"Failed to create kthread: sipa-fill-recv-%d\n",
			ep->id);
		ret = PTR_ERR(receiver->fill_recv_thread);
		receiver->fill_recv_thread = NULL;
		goto destroy;
	}

	*receiver_pp = receiver;
	return 0;

destroy:
	sipa_destroy_skb_receiver(receiver);
	return ret;
}
EXPORT_SYMBOL_GPL(sipa_create_skb_receiver);
