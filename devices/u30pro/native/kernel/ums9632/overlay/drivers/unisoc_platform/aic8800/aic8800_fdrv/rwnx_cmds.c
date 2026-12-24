/**
 ******************************************************************************
 *
 * rwnx_cmds.c
 *
 * Handles queueing (push to IPC, ack/cfm from IPC) of commands issued to
 * LMAC FW
 *
 * Copyright (C) RivieraWaves 2014-2019
 *
 ******************************************************************************
 */

#include <linux/list.h>

#include "rwnx_cmds.h"
#include "rwnx_defs.h"
#include "rwnx_strs.h"
//#define CREATE_TRACE_POINTS
#include "rwnx_events.h"
#include "aicwf_txrxif.h"
#ifdef AICWF_SDIO_SUPPORT
#include "aicwf_sdio.h"
#else
#include "aicwf_usb.h"
#endif
/**
 *
 */
extern int aicwf_sdio_writeb(struct aic_sdio_dev *sdiodev, uint regaddr, u8 val);

void rwnx_cmd_free(struct rwnx_cmd *cmd);

static void cmd_dump(const struct rwnx_cmd *cmd)
{
	printk(KERN_CRIT "tkn[%d]  flags:%04x  result:%3d  cmd:%4d-%-24s - reqcfm(%4d-%-s)\n",
		   cmd->tkn, cmd->flags, cmd->result, cmd->id, RWNX_ID2STR(cmd->id),
		   cmd->reqid, cmd->reqid != (lmac_msg_id_t)-1 ? RWNX_ID2STR(cmd->reqid) : "none");
}

/**
 *
 */
static void cmd_complete(struct rwnx_cmd_mgr *cmd_mgr, struct rwnx_cmd *cmd)
{
	//RWNX_DBG(RWNX_FN_ENTRY_STR);
	lockdep_assert_held(&cmd_mgr->lock);

	cmd->flags |= RWNX_CMD_FLAG_DONE;
	cmd->result = 0;
	complete(&cmd->complete);
}

#if 0
static void aic8800_start_system_reset_flow(struct aic_sdio_dev *aic)
{
    int ret = 0;
    char *event_string = "DHDISDOWN=1";
    char *envp[] = { event_string, NULL };
    printk(KERN_ERR "wlan error reset flow.\n");
    printk(KERN_ERR "send event.\n");
	ret=kobject_uevent_env(&aic->dev->kobj, KOBJ_CHANGE,envp);
	if(!ret)
	   printk(KERN_ERR "wlan error event send.\n");
}
#else
static int rwnx_exception_event(struct rwnx_cmd_mgr *cmd_mgr)
{
#if defined(AICWF_SDIO_SUPPORT)
	struct aic_sdio_dev *pdev = container_of(cmd_mgr, struct aic_sdio_dev, cmd_mgr);
#elif defined(AICWF_USB_SUPPORT)
	struct aic_usb_dev *pdev = container_of(cmd_mgr, struct aic_usb_dev, cmd_mgr);
#else
	struct aic_usb_dev *pdev = NULL;
#endif

	static bool need_send = true;

	char *envp[] = {
		"SYSTEM=WIFI",
		"EVENT=EXCEPTION",
		"SUBEVENT=FW_CRASH",
		NULL};

	if (!need_send)
		return 0;

	if (pdev) {
		kobject_uevent_env(&pdev->dev->kobj, KOBJ_CHANGE, envp);
		need_send = true;
		printk(KERN_CRIT "%s send exception uevent to userspace", __func__);
		return 0;
	}

	return -1;
}
#endif

/* Only the sender (or deferred worker) retires an in-flight slot. */
static int cmd_mgr_finish(struct rwnx_cmd_mgr *mgr, struct rwnx_cmd *cmd)
{
	int ret;

	spin_lock_bh(&mgr->lock);
	if (!(cmd->flags & RWNX_CMD_FLAG_DONE)) {
		cmd->flags |= RWNX_CMD_FLAG_DONE;
		cmd->result = -ETIMEDOUT;
		mgr->state = RWNX_CMD_MGR_STATE_CRASHED;
#ifdef AICWF_SDIO_SUPPORT
		container_of(mgr, struct aic_sdio_dev, cmd_mgr)->bus_if->state = BUS_HOLD_ST;
#endif
		cmd_dump(cmd);
	}
	ret = cmd->result;
	list_del_init(&cmd->list);
	mgr->queue_sz--;
	rwnx_cmd_free(cmd);
	if (!list_empty(&mgr->cmds) && mgr->state == RWNX_CMD_MGR_STATE_INITED)
		WAKE_CMD_WORK(mgr);
	spin_unlock_bh(&mgr->lock);
	return ret;
}

static int cmd_mgr_send(struct rwnx_cmd_mgr *mgr, struct rwnx_cmd *cmd)
{
#ifdef AICWF_SDIO_SUPPORT
	struct aic_sdio_dev *dev = container_of(mgr, struct aic_sdio_dev, cmd_mgr);
#else
	struct aic_usb_dev *dev = container_of(mgr, struct aic_usb_dev, cmd_mgr);
#endif
	int ret;

	aicwf_set_cmd_tx(dev, cmd->a2e_msg, RWNX_CMD_A2EMSG_LEN(cmd->a2e_msg));
	kfree(cmd->a2e_msg);
	wait_for_completion_timeout(&cmd->complete, msecs_to_jiffies(RWNX_80211_CMD_TIMEOUT_MS));
	ret = cmd_mgr_finish(mgr, cmd);
	if (ret == -ETIMEDOUT) {
		mgr->drain(mgr);
		rwnx_exception_event(mgr);
	}
	return ret;
}

static int cmd_mgr_submit(struct rwnx_cmd_mgr *mgr, struct rwnx_cmd *cmd, bool defer)
{
	int ret;

	for (;;) {
		spin_lock_bh(&mgr->lock);
		if (mgr->state != RWNX_CMD_MGR_STATE_INITED) {
			ret = mgr->state == RWNX_CMD_MGR_STATE_CRASHED ? -EPIPE : -ESHUTDOWN;
			goto reject;
		}
		if (!cmd->e2a_msg || list_empty(&mgr->cmds))
			break;
		spin_unlock_bh(&mgr->lock);
		if (in_softirq())
			mdelay(10);
		else
			msleep(50);
	}
	if (mgr->queue_sz >= mgr->max_queue_sz) {
		ret = -ENOMEM;
		goto reject;
	}
	/* A caller-owned reply must never outlive the synchronous call. */
	defer = !cmd->e2a_msg && (defer || !list_empty(&mgr->cmds) ||
				  cmd->id == ME_TRAFFIC_IND_REQ
#ifdef AICWF_ARP_OFFLOAD
				  || cmd->id == MM_SET_ARPOFFLOAD_REQ
#endif
				  );
	cmd->flags |= defer ? RWNX_CMD_FLAG_WAIT_PUSH : RWNX_CMD_FLAG_WAIT_CFM;
	cmd->tkn = mgr->next_tkn++;
	cmd->result = -EINTR;
	init_completion(&cmd->complete);
	list_add_tail(&cmd->list, &mgr->cmds);
	mgr->queue_sz++;
	if (defer)
		WAKE_CMD_WORK(mgr);
	spin_unlock_bh(&mgr->lock);
	return defer ? 0 : cmd_mgr_send(mgr, cmd);

reject:
	kfree(cmd->a2e_msg);
	rwnx_cmd_free(cmd);
	spin_unlock_bh(&mgr->lock);
	return ret;
}

static int cmd_mgr_queue(struct rwnx_cmd_mgr *mgr, struct rwnx_cmd *cmd)
{
	return cmd_mgr_submit(mgr, cmd, false);
}

int cmd_mgr_queue_force_defer(struct rwnx_cmd_mgr *mgr, struct rwnx_cmd *cmd)
{
	return cmd_mgr_submit(mgr, cmd, true);
}

static int cmd_mgr_llind(struct rwnx_cmd_mgr *cmd_mgr, struct rwnx_cmd *cmd)
{
	struct rwnx_cmd *cur, *acked = NULL, *next = NULL;

	RWNX_DBG(RWNX_FN_ENTRY_STR);

	spin_lock_bh(&cmd_mgr->lock);
	list_for_each_entry(cur, &cmd_mgr->cmds, list) {
		if (!acked) {
			if (cur->tkn == cmd->tkn) {
				if (WARN_ON_ONCE(cur != cmd)) {
					cmd_dump(cmd);
				}
				acked = cur;
				continue;
			}
		}
		if (cur->flags & RWNX_CMD_FLAG_WAIT_PUSH) {
				next = cur;
				break;
		}
	}
	if (!acked) {
		printk(KERN_CRIT "Error: acked cmd not found\n");
	} else {
		cmd->flags &= ~RWNX_CMD_FLAG_WAIT_ACK;
		if (RWNX_CMD_WAIT_COMPLETE(cmd->flags))
			cmd_complete(cmd_mgr, cmd);
	}

	if (next) {
	#if 0 //there is no ack
		struct rwnx_hw *rwnx_hw = container_of(cmd_mgr, struct rwnx_hw, cmd_mgr);
		next->flags &= ~RWNX_CMD_FLAG_WAIT_PUSH;
		rwnx_ipc_msg_push(rwnx_hw, next, RWNX_CMD_A2EMSG_LEN(next->a2e_msg));
		kfree(next->a2e_msg);
	#endif
	}
	spin_unlock_bh(&cmd_mgr->lock);

	return 0;
}

void cmd_mgr_task_process(struct work_struct *work)
{
	struct rwnx_cmd_mgr *mgr = container_of(work, struct rwnx_cmd_mgr, cmdWork);
	struct rwnx_cmd *cmd;

	for (;;) {
		spin_lock_bh(&mgr->lock);
		cmd = list_first_entry_or_null(&mgr->cmds, struct rwnx_cmd, list);
		if (!cmd || !(cmd->flags & RWNX_CMD_FLAG_WAIT_PUSH) ||
		    mgr->state != RWNX_CMD_MGR_STATE_INITED) {
			spin_unlock_bh(&mgr->lock);
			return;
		}
		cmd->flags &= ~RWNX_CMD_FLAG_WAIT_PUSH;
		cmd->flags |= RWNX_CMD_FLAG_WAIT_CFM;
		spin_unlock_bh(&mgr->lock);
		if (cmd_mgr_send(mgr, cmd))
			return;
	}
}

static int cmd_mgr_run_callback(struct rwnx_hw *rwnx_hw, struct rwnx_cmd *cmd,
								struct rwnx_cmd_e2amsg *msg, msg_cb_fct cb)
{
	int res;

	if (!cb) {
		return 0;
	}
	//RWNX_DBG(RWNX_FN_ENTRY_STR);
	//spin_lock_bh(&rwnx_hw->cb_lock);
	res = cb(rwnx_hw, cmd, msg);
	//spin_unlock_bh(&rwnx_hw->cb_lock);

	return res;
}

/**
 *

 */
static int cmd_mgr_msgind(struct rwnx_cmd_mgr *cmd_mgr, struct rwnx_cmd_e2amsg *msg,
			  size_t pkt_len, msg_cb_fct cb)
{
#ifdef AICWF_SDIO_SUPPORT
	struct aic_sdio_dev *sdiodev = container_of(cmd_mgr, struct aic_sdio_dev, cmd_mgr);
	struct rwnx_hw *rwnx_hw = sdiodev->rwnx_hw;
#endif
#ifdef AICWF_USB_SUPPORT
	struct aic_usb_dev *usbdev = container_of(cmd_mgr, struct aic_usb_dev, cmd_mgr);
	struct rwnx_hw *rwnx_hw = usbdev->rwnx_hw;
#endif
	struct rwnx_cmd *cmd, *pos;
	bool found = false;
	int ret = 0;

	if (!rwnx_msg_fits(msg, pkt_len))
		return -EPROTO;

	// RWNX_DBG(RWNX_FN_ENTRY_STR);
#ifdef CREATE_TRACE_POINTS
	trace_msg_recv(msg->id);
#endif
	//printk("cmd->id=%x\n", msg->id);
	spin_lock_bh(&cmd_mgr->lock);
	list_for_each_entry_safe(cmd, pos, &cmd_mgr->cmds, list) {
		if (!(cmd->flags & RWNX_CMD_FLAG_DONE) && cmd->reqid == msg->id &&
			(cmd->flags & RWNX_CMD_FLAG_WAIT_CFM)) {

			if (!cmd_mgr_run_callback(rwnx_hw, cmd, msg, cb)) {
				found = true;
				cmd->flags &= ~RWNX_CMD_FLAG_WAIT_CFM;

				if (cmd->e2a_msg) {
#ifdef AICWF_SDIO_SUPPORT
					if (msg->id == MM_SET_RF_CALIB_CFM &&
					    sdiodev->chipid == PRODUCT_ID_AIC8800D80X2) {
						struct rwnx_d80x2_reply *reply = (void *)cmd->e2a_msg;

						rwnx_copy_rf_reply(reply, msg->param, msg->param_len);
						if (!reply->received)
							ret = -EPROTO;
					} else if (msg->id == MM_SET_RF_CALIB_CFM &&
						   msg->param_len != sizeof(struct mm_set_rf_calib_cfm)) {
						ret = -EPROTO;
					} else
#endif
						memcpy(cmd->e2a_msg, msg->param, msg->param_len);
				}
				if (RWNX_CMD_WAIT_COMPLETE(cmd->flags)) {
					cmd_complete(cmd_mgr, cmd);
					cmd->result = ret;
				}

				break;
			}
		}
	}
	spin_unlock_bh(&cmd_mgr->lock);

	if (!found)
		cmd_mgr_run_callback(rwnx_hw, NULL, msg, cb);

	return ret;
}

/**
 *
 */
static void cmd_mgr_print(struct rwnx_cmd_mgr *cmd_mgr)
{
	struct rwnx_cmd *cur;

	spin_lock_bh(&cmd_mgr->lock);
	RWNX_DBG("q_sz/max: %2d / %2d - next tkn: %d\n",
			 cmd_mgr->queue_sz, cmd_mgr->max_queue_sz,
			 cmd_mgr->next_tkn);
	list_for_each_entry(cur, &cmd_mgr->cmds, list) {
		cmd_dump(cur);
	}
	spin_unlock_bh(&cmd_mgr->lock);
}

static void cmd_mgr_drain(struct rwnx_cmd_mgr *cmd_mgr)
{
	struct rwnx_cmd *cur, *nxt;

	RWNX_DBG(RWNX_FN_ENTRY_STR);

	spin_lock_bh(&cmd_mgr->lock);
	list_for_each_entry_safe(cur, nxt, &cmd_mgr->cmds, list) {
		if (cur->flags & RWNX_CMD_FLAG_WAIT_PUSH) {
			list_del_init(&cur->list);
			cmd_mgr->queue_sz--;
			kfree(cur->a2e_msg);
			rwnx_cmd_free(cur);
		} else if (!(cur->flags & RWNX_CMD_FLAG_DONE)) {
			cur->flags |= RWNX_CMD_FLAG_DONE;
			cur->result = -ESHUTDOWN;
			complete(&cur->complete);
		}
	}
	spin_unlock_bh(&cmd_mgr->lock);
}

void rwnx_cmd_mgr_init(struct rwnx_cmd_mgr *cmd_mgr)
{
	RWNX_DBG(RWNX_FN_ENTRY_STR);

	INIT_LIST_HEAD(&cmd_mgr->cmds);
	init_waitqueue_head(&cmd_mgr->idle);
	cmd_mgr->state = RWNX_CMD_MGR_STATE_INITED;
	spin_lock_init(&cmd_mgr->lock);
	cmd_mgr->max_queue_sz = RWNX_CMD_MAX_QUEUED;
	cmd_mgr->queue  = &cmd_mgr_queue;
	cmd_mgr->print  = &cmd_mgr_print;
	cmd_mgr->drain  = &cmd_mgr_drain;
	cmd_mgr->llind  = &cmd_mgr_llind;
	cmd_mgr->msgind = &cmd_mgr_msgind;

	INIT_WORK(&cmd_mgr->cmdWork, cmd_mgr_task_process);
	cmd_mgr->cmd_wq = create_singlethread_workqueue("cmd_wq");
	if (!cmd_mgr->cmd_wq) {
		txrx_err("insufficient memory to create cmd workqueue.\n");
		return;
	}
}

void rwnx_cmd_mgr_stop(struct rwnx_cmd_mgr *mgr)
{
	spin_lock_bh(&mgr->lock);
	mgr->state = RWNX_CMD_MGR_STATE_DEINIT;
	spin_unlock_bh(&mgr->lock);
	mgr->drain(mgr);
	cancel_work_sync(&mgr->cmdWork);
	wait_event(mgr->idle, !READ_ONCE(mgr->users));
	/* Pair with the final sender's wakeup before releasing the manager. */
	spin_lock_bh(&mgr->lock);
	spin_unlock_bh(&mgr->lock);
}

void rwnx_cmd_mgr_deinit(struct rwnx_cmd_mgr *mgr)
{
	if (mgr->state != RWNX_CMD_MGR_STATE_DEINIT)
		rwnx_cmd_mgr_stop(mgr);
	destroy_workqueue(mgr->cmd_wq);
	mgr->cmd_wq = NULL;
}

void aicwf_set_cmd_tx(void *dev, struct lmac_msg *msg, uint len)
{
	u8 *buffer = NULL;
	u16 index = 0;
#ifdef AICWF_SDIO_SUPPORT
	struct aic_sdio_dev *sdiodev = (struct aic_sdio_dev *)dev;
	struct aicwf_bus *bus = sdiodev->bus_if;
#else
	struct aic_usb_dev *usbdev = (struct aic_usb_dev *)dev;
	struct aicwf_bus *bus = NULL;
	if (!usbdev->state) {
		printk("down msg \n");
		return;
	}
	bus = usbdev->bus_if;
#endif
	buffer = bus->cmd_buf;

	memset(buffer, 0, CMD_BUF_MAX);
	buffer[0] = (len+4) & 0x00ff;
	buffer[1] = ((len+4) >> 8) &0x0f;
	buffer[2] = 0x11;
    if (sdiodev->chipid == PRODUCT_ID_AIC8801 || sdiodev->chipid == PRODUCT_ID_AIC8800DC ||
        sdiodev->chipid == PRODUCT_ID_AIC8800DW)
        buffer[3] = 0x0;
    else if (sdiodev->chipid == PRODUCT_ID_AIC8800D80 || sdiodev->chipid == PRODUCT_ID_AIC8800D80X2)
	    buffer[3] = crc8_ponl_107(&buffer[0], 3); // crc8
	index += 4;
	//there is a dummy word
	index += 4;

	//make sure little endian
	put_u16(&buffer[index], msg->id);
	index += 2;
	put_u16(&buffer[index], msg->dest_id);
	index += 2;
	put_u16(&buffer[index], msg->src_id);
	index += 2;
	put_u16(&buffer[index], msg->param_len);
	index += 2;
	memcpy(&buffer[index], (u8 *)msg->param, msg->param_len);

	aicwf_bus_txmsg(bus, buffer, len + 8);
}

