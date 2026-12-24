"""Offline fault injection. Compile driver code with small host-side kernel stubs."""
import unittest

import test_f50_drivers as rf
from test_f50_drivers import AIC, run_c, section

SDIO = AIC / 'aicwf_sdio.c'
BSP = AIC.parent / 'aic8800_bsp/aicsdio.c'
MAIN = AIC / 'rwnx_main.c'
TXRX = AIC / 'aicwf_txrxif.c'
CMD = AIC / 'rwnx_cmds.c'
TX = AIC / 'rwnx_msg_tx.c'


def function(path, signature):
    return section(path, signature, '\n}') + '\n}\n'


BASE = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <pthread.h>
typedef uint32_t u32,u32_l;
typedef uint16_t u16,u16_l,lmac_msg_id_t;
typedef uint8_t u8,u8_l;
#define AICWF_SDIO_SUPPORT
#define CONFIG_RWNX_FULLMAC
#define CONFIG_PLATFORM_ZTE
#define CONFIG_GPIO_WAKEUP
#define CONFIG_AIC_POWER_RESET
#define CONFIG_OOB
#define PRODUCT_ID_AIC8801 1
#define PRODUCT_ID_AIC8800DC 2
#define PRODUCT_ID_AIC8800DW 3
#define PRODUCT_ID_AIC8800D80 4
#define PRODUCT_ID_AIC8800D80X2 5
#define BUS_DOWN_ST 0
#define BUS_UP_ST 1
#define BUS_HOLD_ST 2
#define ARRAY_SIZE(x) (sizeof(x)/sizeof((x)[0]))
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x,y) ((x)=(y))
#define RWNX_DBG(...)
#define AICWFDBG(...)
#define printk(...)
#define pr_err(...)
#define sdio_err(...)
#define sdio_dbg(...)
#define txrx_err(...)
#define dev_err(...)
#define BIT(x) (1u<<(x))
#define container_of(p,t,m) ((t *)((char *)(p)-offsetof(t,m)))
#define msecs_to_jiffies(x) (x)
#define kfree free
#define atomic_set(p,v) (*(p)=(v))
#define init_completion(p) (*(p)=0)
#define complete(p) (++*(p))
#define spin_lock_bh(p) assert(!pthread_mutex_lock(p))
#define spin_unlock_bh(p) assert(!pthread_mutex_unlock(p))
#define lockdep_assert_held(p) assert(pthread_mutex_trylock(p)==EBUSY)
#define EPROBE_DEFER 517
'''


def rf_code():
    return rf.F50Tests.rf_fixture().split('int main(void)')[0]


@unittest.skipUnless(rf.CC, 'requires host C compiler')
class Lifecycle(unittest.TestCase):
    def test_rf_sizes_errno_and_short_read(self):
        run_c(rf_code() + r'''
int main(void){
 struct chip chip={5};
 struct rwnx_hw hw={.sdiodev=&chip};
 struct mm_set_rf_calib_req_v2 req={0};
 loff_t sizes[]={0,535,537,((loff_t)1<<32)+536,((loff_t)1<<40)};
 for(int i=0;i<5;i++){
  file_size=sizes[i];
  assert(rwnx_plat_rf_file_load_8800d80x2(&hw,&req)==-EINVAL);
  assert(!allocations && opens==closes);
 }
 file_size=536;
 read_error=535;assert(rwnx_plat_rf_file_load_8800d80x2(&hw,&req)==-EIO);
 read_error=-EINTR;assert(rwnx_plat_rf_file_load_8800d80x2(&hw,&req)==-EINTR);
 assert(allocations==2 && closes==opens);
 file_size=-EACCES;assert(rwnx_plat_rf_file_load_8800d80x2(&hw,&req)==-EACCES);
 assert(!req.cal_res.magic_num);
}
''')

    def test_vendor_reply_retry_and_new_generation(self):
        run_c(rf_code() + r'''
int main(void){
 struct chip chip={5};
 struct rwnx_hw hw={.sdiodev=&chip};
 struct wiphy w={&hw};
 struct mm_set_rf_calib_cfm c={0};
 wire_len=568;file_size=-ENOENT;
 assert(!rwnx_send_rf_calib_req(&hw,&c));
 u64 gen=hw.rf_calib_generation;
 nl_failure=3;
 assert(aicwf_vendor_get_rf_calib(&w,NULL,NULL,0)==-EIO);
 assert(hw.rf_calib_ready && !hw.rf_calib_sending);
 nl_failure=0;assert(!aicwf_vendor_get_rf_calib(&w,NULL,NULL,0));
 assert(!hw.rf_calib_ready);
 for(int i=0;i<2;i++){
  assert(!rwnx_send_rf_calib_req(&hw,&c));
  assert(hw.rf_calib_generation>gen);
  publish=&hw;nl_failure=i?3:0;
  assert(aicwf_vendor_get_rf_calib(&w,NULL,NULL,0)==(i?-EIO:0));
  assert(hw.rf_calib_ready && !hw.rf_calib_sending && hw.rf_calib_buffer[0]==42);
  gen=hw.rf_calib_generation;
 }
}
''')

    def test_rx_demux_and_rf_confirmations(self):
        run_c(command_code() + r'''
int main(void){
 init();
 struct aicwf_rx_priv rx={.sdiodev=&sd};
 size_t len;
 for(int n=1;n<4;n++){
  u8 *p=calloc(n,1);aicwf_rx_block(&rx,p,n);free(p);
 }
 assert(rx.malformed_frames==3);
 u8 bad[][8]={{255,255,0x11},{255,255,0},{1,0,0x11},{4,0,0x12}};
 for(int i=0;i<4;i++)aicwf_rx_block(&rx,bad[i],i==2?5:8);
 assert(rx.malformed_frames==7);
 assert(aicwf_rx_step(bad[0],65539,&len)==-EPROTO);
 assert(aicwf_rx_step(bad[0],65540,&len)==65540);
 _Alignas(u32) u8 frame[4+sizeof(struct ipc_e2a_msg)]={0};
 frame[2]=SDIO_TYPE_CFG_CMD_RSP;
 struct ipc_e2a_msg *msg=(void *)(frame+4);
 for(int n=1;n<12;n++){
  frame[0]=n;aicwf_rx_block(&rx,frame,4+roundup(n,4));
 }
 assert(rx.malformed_frames==18);
 frame[0]=12;
 u16 ids[]={0xffff,1024,1023,2*1024+3};
 for(int i=0;i<4;i++){msg->id=ids[i];aicwf_rx_block(&rx,frame,16);}
 assert(rx.malformed_frames==22);
 msg->id=MM_SET_RF_CALIB_CFM;
 msg->param_len=568;
 aicwf_rx_block(&rx,frame,16);
 assert(rx.malformed_frames==23);
 assert(cmd_mgr_msgind(&sd.cmd_mgr,msg,12,NULL)==-EPROTO);
 int sizes[]={0,17,567,569,16,568};
 for(int i=0;i<6;i++){
  struct rwnx_d80x2_reply out={0};
  struct rwnx_cmd *cmd=begin(&out);
  int n=sizes[i];
  frame[0]=(12+n)&255;frame[1]=(12+n)>>8;msg->param_len=n;
  memset(frame+16,0x55,n);
  aicwf_rx_block(&rx,frame,4+roundup(12+n,4));
  assert(cmd->complete==1 && cmd_mgr_finish(&sd.cmd_mgr,cmd)==(i<4?-EPROTO:0));
  assert(out.received==(i<4?0:n));
  if(i>=4)assert(((u8 *)&out.data)[n-1]==0x55);
 }
 assert(rx.malformed_frames==27 && !sd.cmd_mgr.queue_sz);
}
''')

    def test_pool_queue_errors_and_timeout_race(self):
        run_c(command_code() + r'''
static pthread_barrier_t barrier;
static void *late(void *p){
 pthread_barrier_wait(&barrier);
 cmd_mgr_msgind(&sd.cmd_mgr,p,580,NULL);
 return NULL;
}
int main(void){
 init();
 struct rwnx_cmd_mgr *mgr=&sd.cmd_mgr;
 for(int i=0;i<40;i++)assert(rwnx_cmd_malloc());
 assert(send_one()==-ENOMEM && freed==1 && !awake && !mgr->users);
 for(int i=0;i<40;i++)rwnx_cmd_free(&cmd_array[i]);
 mgr->state=RWNX_CMD_MGR_STATE_CRASHED;
 assert(send_one()==-EPIPE && freed==2 && !awake);
 mgr->state=RWNX_CMD_MGR_STATE_DEINIT;
 assert(send_one()==-ESHUTDOWN && freed==3);
 mgr->state=RWNX_CMD_MGR_STATE_INITED;
 mgr->max_queue_sz=0;
 assert(send_one()==-ENOMEM && freed==4 && !cmd_array[0].used && !awake);
 mgr->max_queue_sz=16;
 assert(send_one()==-ETIMEDOUT && freed==5 && !cmd_array[0].used && !awake);
 struct ipc_e2a_msg msg={.id=MM_SET_RF_CALIB_CFM,.param_len=568};
 pthread_barrier_init(&barrier,NULL,2);
 for(int i=0;i<102;i++){
  mgr->state=RWNX_CMD_MGR_STATE_INITED;
  struct rwnx_d80x2_reply out={0};
  struct rwnx_cmd *cmd=begin(&out);
  pthread_t t;
  if(i==0)cmd_mgr_msgind(mgr,&msg,580,NULL);
  if(i>=2){assert(!pthread_create(&t,NULL,late,&msg));pthread_barrier_wait(&barrier);}
  int rc=cmd_mgr_finish(mgr,cmd);
  if(i==1)cmd_mgr_msgind(mgr,&msg,580,NULL);
  if(i>=2)pthread_join(t,NULL);
  if(i<2)assert(rc==(i?-ETIMEDOUT:0));
  assert((rc==-ETIMEDOUT && !out.received) || (!rc && out.received==568));
  assert(!cmd->used && !mgr->queue_sz && list_empty(&mgr->cmds));
 }
 pthread_barrier_destroy(&barrier);
}
''')


def command_code():
    return (BASE + section(AIC/'lmac_msg.h', '#define DRIVER_GET_WIFI_CALRES_MAGIC_NUM',
                           'struct mm_get_mac_addr_req') + r'''
#define IPC_E2A_MSG_PARAM_SIZE 256
#define RWNX_CMD_E2AMSG_LEN_MAX 1024
#define rwnx_cmd_e2amsg ipc_e2a_msg
#define rwnx_cmd_a2emsg lmac_msg
#define RWNX_CMD_A2EMSG_LEN(m) (sizeof(struct lmac_msg)+(m)->param_len)
#define MM_SET_RF_CALIB_CFM 1
#define MM_SET_STACK_START_REQ 7
#define ME_TRAFFIC_IND_REQ 8
#define TASK_MM 0
#define TASK_DBG 2
#define TASK_TDLS 3
#define TASK_SCANU 4
#define TASK_ME 5
#define TASK_SM 6
#define TASK_APM 7
#define TASK_MESH 8
#define MSG_T(id) ((id)>>10)
#define MSG_I(id) ((id)&1023)
#define WAKE_CMD_WORK(m) ((void)0)
#define spin_lock_irqsave(p,f) spin_lock_bh(p)
#define spin_unlock_irqrestore(p,f) spin_unlock_bh(p)
typedef pthread_mutex_t spinlock_t;
struct list_head {struct list_head *prev,*next;};
#define list_empty(h) ((h)->next==(h))
static void list_add_tail(struct list_head *n,struct list_head *h){
 n->prev=h->prev;n->next=h;h->prev->next=n;h->prev=n;
}
static void list_del_init(struct list_head *n){
 n->prev->next=n->next;n->next->prev=n->prev;n->next=n->prev=n;
}
#define list_for_each_entry_safe(c,t,h,m) for(struct list_head *n=(h)->next,*q; \
 n!=(h) && (q=n->next,c=container_of(n,struct rwnx_cmd,m),1); n=q)
struct lmac_msg {u16 id,dest_id,src_id,param_len;u32 param[];};
struct ipc_e2a_msg {u16 id,dest,src,param_len;u32 pattern,param[256];};
struct rwnx_hw;
struct rwnx_cmd;
typedef int (*msg_cb_fct)(struct rwnx_hw *,struct rwnx_cmd *,struct ipc_e2a_msg *);
''' + section(AIC/'rwnx_cmds.h','#define RWNX_CMD_FLAG_NONBLOCK','#ifdef CONFIG_RWNX_FHOST') +
            section(AIC/'rwnx_cmds.h','enum rwnx_cmd_mgr_state {','struct rwnx_cmd_mgr {').replace(
                'struct completion complete;', 'int complete;') + r'''
struct rwnx_cmd_mgr {
 int state,queue_sz,max_queue_sz,users,next_tkn,idle;
 struct list_head cmds;
 spinlock_t lock;
 int (*queue)(struct rwnx_cmd_mgr *,struct rwnx_cmd *);
 int (*msgind)(struct rwnx_cmd_mgr *,struct ipc_e2a_msg *,size_t,msg_cb_fct);
 void (*drain)(struct rwnx_cmd_mgr *);
};
struct aicwf_bus {int state;} bus={BUS_UP_ST};
struct aic_sdio_dev {
 struct rwnx_cmd_mgr cmd_mgr;struct rwnx_hw *rwnx_hw;struct aicwf_bus *bus_if;
 int chipid,stopping;
} sd={.bus_if=&bus,.chipid=5};
struct rwnx_hw {struct aic_sdio_dev *sdiodev;struct rwnx_cmd_mgr *cmd_mgr;int sdio_env;} hw={&sd,&sd.cmd_mgr};
static int awake,freed;
#undef kfree
#define kfree(p) (freed++,free(p))
#define rwnx_wakeup_lock(p) (++awake)
#define rwnx_wakeup_unlock(p) (--awake)
#define wake_up_all(p) ((void)0)
#define cmd_dump(c) ((void)0)
#define in_softirq() 0
#define mdelay(x) abort()
#define msleep(x) abort()
#define aicwf_set_cmd_tx(...) ((void)0)
#define wait_for_completion_timeout(...) ((void)0)
#define rwnx_exception_event(p) ((void)0)
''' + section(TX,'#define RWNX_CMD_ARRAY_SIZE','/********') +
            section(TX,'struct rwnx_cmd *rwnx_cmd_malloc(', 'int rwnx_init_cmd_array(') +
            function(CMD,'static void cmd_complete(') +
            section(CMD,'static int cmd_mgr_finish(', 'static int cmd_mgr_llind(') +
            section(CMD,'static int cmd_mgr_run_callback(', 'static void cmd_mgr_print(') +
            function(CMD,'static void cmd_mgr_drain(') +
            section(TX,'static int rwnx_send_msg1(', '/********') + r'''
static void init(void){
 struct rwnx_cmd_mgr *m=&sd.cmd_mgr;
 m->queue=cmd_mgr_queue;m->msgind=cmd_mgr_msgind;m->drain=cmd_mgr_drain;
 m->state=RWNX_CMD_MGR_STATE_INITED;m->max_queue_sz=16;
 m->cmds.next=m->cmds.prev=&m->cmds;
 sd.rwnx_hw=&hw;
 pthread_mutex_init(&m->lock,NULL);pthread_mutex_init(&cmd_array_lock,NULL);
}
static int send_one(void){
 struct lmac_msg *req=calloc(1,sizeof(*req));
 return rwnx_send_msg(&hw,req->param,1,MM_SET_RF_CALIB_CFM,NULL);
}
static struct rwnx_cmd *begin(void *out){
 struct rwnx_cmd *cmd=rwnx_cmd_malloc();assert(cmd);
 cmd->flags=RWNX_CMD_FLAG_WAIT_CFM;cmd->reqid=MM_SET_RF_CALIB_CFM;
 cmd->e2a_msg=out;cmd->complete=0;
 list_add_tail(&cmd->list,&sd.cmd_mgr.cmds);sd.cmd_mgr.queue_sz++;return cmd;
}
static msg_cb_fct mm_hdlrs[3],dbg_hdlrs[3],tdls_hdlrs[3],scan_hdlrs[3],
 me_hdlrs[3],sm_hdlrs[3],apm_hdlrs[3],mesh_hdlrs[3];
''' + section(AIC/'rwnx_msg_rx.c','#define RWNX_HANDLERS','void rwnx_rx_handle_print(') + r'''
#define RX_HWHRD_LEN 60
#define RX_ALIGNMENT 4
#define roundup(n,a) (((n)+(a)-1)&~((a)-1))
#define SDIO_TYPE_CFG 0x10
#define SDIO_TYPE_CFG_CMD_RSP 0x11
#define SDIO_TYPE_CFG_DATA_CFM 0x12
#define SDIO_TYPE_CFG_PRINT 0x13
#define __dev_alloc_skb(...) NULL
#define skb_put_data(...) abort()
#define rwnx_rxdataind_aicwf(...) abort()
#define aicwf_sdio_host_tx_cfm_handler(...) abort()
#define rwnx_rx_handle_print(...) abort()
#define kmemdup(p,n,f) memcpy(malloc(n),p,n)
struct aicwf_rx_priv {struct aic_sdio_dev *sdiodev;int malformed_frames;};
''' + section(TXRX, 'static int aicwf_rx_step(', '#endif\n\nint aicwf_process_rxframes'))

BUS = r'''
#define CONFIG_SDIO_PWRCTRL
#define LINUX_VERSION_CODE 612
#define KERNEL_VERSION(a,b,c) (100*(a)+(b))
#define IRQF_NO_AUTOEN 16
#define IRQF_NO_SUSPEND 4
#define IRQF_TRIGGER_RISING 1
#define IRQF_TRIGGER_FALLING 2
#define IRQF_TRIGGER_MASK 3
#define IORESOURCE_IRQ 0
#define IORESOURCE_IRQ_HIGHLEVEL 0
#define IORESOURCE_IRQ_SHAREABLE 0
#define IRQ_HANDLED 1
#define guard(x) (void)
#define MMC_CAP_NONREMOVABLE 8
#define SDIO_ACTIVE_ST 1
#define SDIO_SLEEP_ST 0
#define SDIOWIFI_PWR_CTRL_INTERVAL 10
#define CMD_BUF_MAX 1536
#define IS_ERR(x) ((intptr_t)(x)<0)
#define PTR_ERR(x) ((intptr_t)(x))
typedef int irqreturn_t;
struct device {void *data;int wake,pm,refs;};
struct mmc_host {int caps;};
struct mmc_card {struct mmc_host *host;struct sdio_func *sdio_func[2];};
struct sdio_func {struct device dev;struct mmc_card *card;int num,vendor,device;void (*irq_handler)(struct sdio_func *);};
struct sdio_device_id {int id;};
struct aicwf_bus {
 struct {struct aic_sdio_dev *sdio;} bus_priv;
 struct device *dev;void *ops,*cmd_buf;
 int state,busirq_trgg,bustx_trgg,busrx_trgg;
 void *busirq_thread,*bustx_thread,*busrx_thread;
};
struct aicwf_txpipe {struct pool {void *data;} *pool[1];};
struct aicwf_tx_priv {struct aicwf_txpipe *tx_pipe;void *kmal_buf,*head,*tail;int tx_pktcnt;};
struct aicwf_rx_priv {int id;};
struct rwnx_cmd_mgr {void *cmd_wq;int state;pthread_mutex_t lock;};
struct aic_sdio_dev {
 struct device *dev;struct sdio_func *func,*func2,*func_msg;
 struct rwnx_hw *rwnx_hw;struct aicwf_bus *bus_if;
 int chipid,state,oob_enable,stopping,is_bus_suspend,active_duration,pwrctrl_trgg;
 void *pwrctl_tsk;struct aicwf_tx_priv *tx_priv;struct aicwf_rx_priv *rx_priv;
 struct rwnx_cmd_mgr cmd_mgr;
};
struct rwnx_plat {struct aic_sdio_dev *sdiodev;int enabled;};
struct rwnx_hw {
 struct rwnx_plat *plat;struct aic_sdio_dev *sdiodev;struct rwnx_cmd_mgr *cmd_mgr;
 struct device *dev;struct wiphy *wiphy;
 void *apmStaloss_wq,*sw_txhdr_cache;int ws_rx,ws_tx,ws_pwrctrl,ws_irqrx,fwlog_en;
};
struct wiphy {struct rwnx_hw hw;int mgmt_stypes;};
struct aicbsp_feature_t {int irqf,fwlog_en,hwinfo;};
struct rwnx_vif {int ndev;struct rwnx_hw *rwnx_hw;};
struct mm_set_stack_start_cfm {int is_5g_support;};
static struct rwnx_plat *g_rwnx_plat;
static struct aic_sdio_dev *g_sdiodev,*hostwake_owner;
static struct mmc_host host;
static struct mmc_card card={&host};
static struct sdio_func func={.num=1,.card=&card};
static int wakeup_enable,hostwake_irq_num,hostwake_lock,wifi_wk_host_gpio;
static int fault,allocs,threads,starts,armed,enables,requests,frees,fw_stop,detached;
static void *cookie;
static irqreturn_t (*handler)(int,void *);
static void *alloc(size_t n){allocs++;return calloc(1,n);}
static void release(void *p){if(p){assert(--allocs>=0);free(p);}}
#undef kfree
#define kfree release
#define dev_set_drvdata(d,v) ((d)->data=(v))
#define dev_get_drvdata(d) ((d)->data)
#define get_device(d) (++(d)->refs)
#define put_device(d) (--(d)->refs)
#define aicbsp_get_feature(f,p) memset(f,0,sizeof(*(f)))
#define gpio_to_irq(g) (fault==7?-EPROBE_DEFER:29)
#define device_init_wakeup(d,v) ((d)->wake=(v),0)
#define dev_pm_set_wake_irq(d,n) (fault==8?-EINVAL:((d)->pm=1,0))
#define dev_pm_clear_wake_irq(d) ((d)->pm=0)
#define rwnx_wakeup_lock_timeout(w,t) assert((w)==42)
static int request_irq(int irq,irqreturn_t (*h)(int,void *),int flags,char *name,void *p){
 struct aic_sdio_dev *sd=p;
 assert(irq==29 && (flags&IRQF_NO_AUTOEN) && !cookie && sd->bus_if->busirq_thread);
 assert(sd->bus_if->busirq_trgg==0);
 if(fault==9)return -EBUSY;
 requests++;cookie=sd;handler=h;return 0;
}
static int enable_irq_wake(int irq){assert(cookie && !armed);if(fault==10)return -EIO;armed=1;return 0;}
static void enable_irq(int irq){
 assert(armed && hostwake_owner==cookie);
 struct rwnx_plat *saved=g_rwnx_plat;g_rwnx_plat=NULL;
 assert(handler(irq,cookie)==IRQ_HANDLED);g_rwnx_plat=saved;enables++;
}
#define disable_irq_wake(n) assert(armed--==1)
static void free_irq(int n,void *p){assert(p && p==cookie && !armed);cookie=NULL;frees++;}
#define sdio_claim_host(f) ((void)0)
#define sdio_release_host(f) ((void)0)
#define sdio_release_irq(f) ((f)->irq_handler=NULL)
static void aicwf_sdio_hal_irqhandler(struct sdio_func *f){}
#define aicwf_sdio_writeb(...) 0
#define aicwf_sdio_chipmatch(s,v,d) ((s)->chipid=5,0)
#define aicwf_sdio_func_init(s) 0
#define aicwf_sdiov3_func_init(s) (fault==1?-EIO:0)
#define aicwf_sdio_func_deinit(s) assert(!(s)->rwnx_hw || (s)->stopping)
#define device_disable_async_suspend(d) ((void)0)
#define spin_lock_init(...)
#define sema_init(...)
#define init_waitqueue_head(...)
#define timer_setup(...)
#define timer_shutdown_sync(...)
#define cancel_work_sync(p) assert(!threads)
#define aicwf_frame_queue_init(...)
#define aicwf_txpipe_join(...)
#define aicwf_txpipe_destroy(...)
#define tx_pipeline 0
#define aicwf_txpipe_create(...) NULL
#define aicwf_tx_init(s) alloc(sizeof(struct aicwf_tx_priv))
#define aicwf_rx_init(s) (fault==5?NULL:alloc(sizeof(struct aicwf_rx_priv)))
#define aicwf_tx_deinit release
#define aicwf_rx_deinit release
static int aicwf_sdio_bus_ops;
#define complete_all(p) complete(p)
#define aicwf_bus_stop(b) assert((b)->state==BUS_DOWN_ST)
#define kthread_run(...) start_thread()
static void *start_thread(void){
 if(++starts==3 && fault==6)return (void *)(intptr_t)-EAGAIN;
 threads++;return alloc(1);
}
static void kthread_stop(void *p){assert(!cookie && --threads>=0);release(p);}
#define aicwf_bus_start(b) (fault==12?-EIO:((b)->state=BUS_UP_ST,0))
#define kzalloc(n,f) ((fault==3 && (n)==sizeof(struct rwnx_plat))?NULL:alloc(n))
#define list_for_each_entry(v,h,f) for(v=&vif0;v;v=NULL)
#define list_for_each_entry_safe(v,t,h,f) list_for_each_entry(v,h,f)
static struct rwnx_vif vif0={1};
#define netif_device_detach(n) (++detached)
#define netif_tx_disable(n) assert(detached)
#define rtnl_lock()
#define rtnl_unlock()
#define rwnx_cmd_mgr_stop(m) ((m)->state=0)
#define rwnx_cmd_mgr_deinit(m) release((m)->cmd_wq)
#define destroy_workqueue(p) release(p)
#define kmem_cache_destroy(p) release(p)
#define aicwf_wakeup_lock_deinit(h) assert(!threads && !cookie && !(h)->sdiodev->rwnx_hw)
#define wiphy_free(p) release(p)
#define rwnx_platform_off(h,c) assert(!threads && !cookie)
'''


def irq_code(file):
    return (function(file,'static irqreturn_t rwnx_hostwake_irq_handler(')
            + function(file, ('static ' if file == BSP else '')+'int rwnx_register_hostwake_irq(')
            + function(file,'int rwnx_unregister_hostwake_irq('))


def probe_code():
    # Keep the driver's allocation, first firmware call, RF call and unwind labels.
    # Omit band/feature advertising, interface registration and the post-probe power cycle.
    return (BASE + BUS + irq_code(SDIO) +
            function(TXRX, 'int aicwf_bus_init(') + function(TXRX,'void aicwf_bus_deinit(') +
            function(SDIO,'void aicwf_sdio_release(') + function(SDIO,'int aicwf_sdio_bus_init(') +
            r'''
static int nodes,fdrv_sdio_ready,rwnx_driver_err,hostif_register_done,unregistered;
#define of_find_compatible_node(...) (fault==2?NULL:(nodes++,(struct device_node *)1))
#define of_get_named_gpio(...) (fault==13?-EPROBE_DEFER:123)
#define gpio_is_valid(n) ((n)>=0)
#define of_node_put(p) (--nodes)
#define wiphy_new(...) (fault==4?NULL:alloc(sizeof(struct wiphy)))
#define wiphy_priv(w) (&(w)->hw)
#define rwnx_platform_get_dev(p) ((p)->sdiodev->dev)
#define aicwf_wakeup_lock_init(h) ((h)->ws_rx=fault==14?0:42,(h)->ws_tx=(h)->ws_irqrx=(h)->ws_pwrctrl=1)
#define rwnx_init_aic(h) ((h)->cmd_mgr->cmd_wq=fault==15?NULL:alloc(1))
#define set_wiphy_dev(...)
#define KMEM_CACHE(...) (fault==16?NULL:alloc(1))
#define wiphy_err(...)
#define INIT_WORK(...)
#define create_singlethread_workqueue(n) (fault==17?NULL:alloc(1))
#define rwnx_default_mgmt_stypes 0
#define tasklet_init(...)
static int rwnx_ic_system_init(struct rwnx_hw *h){
 assert(cookie==h->sdiodev && armed && threads==4 && h->ws_rx==42);
 assert(h->sdiodev->bus_if->busirq_trgg==1 && g_rwnx_plat==h->plat);
 return 0;
}
static int testmode;
struct mm_set_rf_calib_cfm {int gain[4];};
#define rwnx_send_txpwr_idx_req(...) 0
#define rwnx_send_txpwr_ofst_req(...) 0
#define aicwf_set_rf_config_8800dc(...) 0
#define rwnx_send_txpwr_lvl_v3_req(...) 0
#define rwnx_send_txpwr_ofst2x_req(...) 0
#define rwnx_send_txpwr_lvl_v4_req(...) 0
#define rwnx_send_txpwr_ofst2x_v2_req(...) 0
#define rwnx_send_txpwr_lvl_adj_req(...) 0
#define rwnx_send_rf_calib_req(...) (fault==11?-EPROTO:0)
''' + function(AIC/'aicwf_compat_8800d80.c','int aicwf_set_rf_config_8800d80(') +
            function(MAIN,'int rwnx_ic_rf_init(') + r'''
static int rwnx_cfg80211_init(struct rwnx_plat *rwnx_plat,void **platform_data){
 struct wiphy *wiphy;struct rwnx_hw *rwnx_hw;struct aicbsp_feature_t feature={0};int ret;
''' + section(MAIN,'wiphy = wiphy_new(', 'rwnx_hw->mod_params = &rwnx_mod_params;') +
            section(MAIN,'aicwf_wakeup_lock_init(rwnx_hw);','#ifdef CONFIG_FILTER_TCP_ACK') +
            section(MAIN,'INIT_WORK(&rwnx_hw->apmStalossWork','    //ret = rwnx_send_set_stack_start_req') +
            section(MAIN,'//init ic rf','#ifdef CONFIG_USE_CUSTOMER_MAC') +
            section(MAIN,'*platform_data = rwnx_hw;', 'err_add_interface:') +
            section(MAIN,'err_lmac_reqs:', 'extern int fw_redir;') +
            function(AIC/'rwnx_platform.c','int rwnx_platform_init(') +
            function(AIC/'sdio_host.c','int aicwf_rwnx_sdio_platform_init(') +
            function(MAIN,'void aicwf_hostif_ready(') + function(MAIN,'void aicwf_hostif_fail(') +
            section(SDIO,'static bool sdio_registered;', 'void aicwf_sdio_probe_(') + r'''
static void rwnx_cfg80211_deinit(struct rwnx_hw *h){
 assert(unregistered && !threads && !cookie && fw_stop && h->sdiodev->stopping);
 destroy_workqueue(h->apmStaloss_wq);kmem_cache_destroy(h->sw_txhdr_cache);
 rwnx_cmd_mgr_deinit(h->cmd_mgr);h->sdiodev->rwnx_hw=NULL;wiphy_free(h->wiphy);
}
#define rwnx_send_set_stack_start_req(h,...) do {assert(threads==4 && armed && (h)->sdiodev->stopping);fw_stop++;}while(0)
''' + function(AIC/'rwnx_platform.c','void rwnx_platform_deinit(') +
            function(MAIN,'void rwnx_cfg80211_stop(') + function(SDIO,'static void aicwf_sdio_destroy(') +
            function(SDIO,'static void aicwf_sdio_remove(') + r'''
#define sdio_unregister_driver(p) do {aicwf_sdio_remove(&func);unregistered++;}while(0)
''' + function(SDIO,'void aicwf_sdio_exit('))


@unittest.skipUnless(rf.CC, 'requires host C compiler')
class SDIOLifecycle(unittest.TestCase):
    def test_probe_irq_and_staged_failure(self):
        run_c(probe_code() + r'''
int main(void){
 int errors[]={0,-EIO,-ENODEV,-ENOMEM,-ENOMEM,-ENOMEM,-EAGAIN,-EPROBE_DEFER,-EINVAL,
               -EBUSY,-EIO,-EPROTO,-EIO,-EPROBE_DEFER,-ENOMEM,-ENOMEM,-ENOMEM,-ENOMEM};
 for(fault=1;fault<ARRAY_SIZE(errors);fault++){
  starts=hostif_register_done=0;
  assert(aicwf_sdio_probe(&func,NULL)==errors[fault]);
  assert(hostif_register_done==1 && rwnx_driver_err==errors[fault]);
  assert(!fdrv_sdio_ready && !g_rwnx_plat && !g_sdiodev && !func.dev.data);
  assert(!host.caps && !threads && !cookie && !armed && !allocs && !nodes);
  assert(!func.dev.wake && !func.dev.pm && !hostwake_owner && frees==requests);
 }
 assert(enables==1);
}
''')

    def test_unregister_before_platform_destroy(self):
        run_c(probe_code() + r'''
int main(void){
 assert(!aicwf_sdio_probe(&func,NULL));
 assert(hostif_register_done==1 && !rwnx_driver_err && g_rwnx_plat->enabled);
 assert(fdrv_sdio_ready && armed && enables==1);
 assert(!rwnx_register_hostwake_irq(g_sdiodev) && requests==1);
 sdio_registered=true;
 aicwf_sdio_exit();aicwf_sdio_exit();
 assert(unregistered==1 && fw_stop==1 && detached==1 && !threads);
 assert(!g_sdiodev && !g_rwnx_plat && !fdrv_sdio_ready && !func.dev.data);
 assert(!func.dev.refs && !allocs && !cookie && !armed && frees==1);
}
''')

    def test_suspend_and_reopen_rollback(self):
        run_c(BASE + BUS + irq_code(SDIO) + r'''
typedef int mmc_pm_flag_t;
static int caps,pm_ret,fw_wifi_power_on=1,fdrv_sdio_ready=1,power_off,reset;
#define MMC_PM_KEEP_POWER 1
#define sdio_get_host_pm_caps(f) caps
#define sdio_set_host_pm_flags(f,v) pm_ret
#define down_interruptible(p) 0
#define up(p)
#define aicwf_sdio_pwr_stctl(...) 0
#define RWNX_CMD_MGR_STATE_INITED 1
#define rwnx_send_dbg_mem_block_write_req(...) 0
#define rwnx_send_dbg_mem_read_req(...) 0
#define rwnx_send_set_stack_start_req(...) (fault==21?-EIO:0)
#define rwnx_ic_rf_init(h) (fault==11?-EPROTO:0)
#define rwnx_send_reset(h) (++reset,0)
#define rwnx_send_version_req(...) 0
#define rwnx_send_me_config_req(...) 0
#define rwnx_send_me_chan_config_req(...) 0
#define rwnx_send_vendor_swconfig_req(...) 0
#define get_testmode() 0
static int testmode,fw_redir;
struct dbg_mem_read_cfm {int memdata;};
struct mm_add_if_cfm {int id;};
struct net_device {struct rwnx_vif vif;};
#define netdev_priv(n) (&(n)->vif)
#define msleep(t)
#define AIC_PWR_ON 1
#define AIC_PWR_OFF 0
#define aicbsp_set_subsys(s,on) ((on)?1:(++power_off,0))
#define do_fdrv_sdio_recovery() (fault==20?-EAGAIN:0)
''' + function(SDIO,'static int aicwf_sdio_suspend(') +
              function(MAIN,'int rwnx_cfg80211_reinit(') +
              section(MAIN,'static int rwnx_open(', 'while(test_bit(RWNX_DEV_STARTED') + r'''
 return 0;
}
int main(void){
 struct aicwf_bus bus={.state=BUS_UP_ST,.busirq_thread=&bus};
 struct rwnx_hw hw={.ws_rx=42};
 struct aic_sdio_dev sd={.dev=&func.dev,.bus_if=&bus,.rwnx_hw=&hw,.chipid=5,.oob_enable=1};
 struct net_device net={.vif={1,&hw}};
 hw.sdiodev=bus.bus_priv.sdio=&sd;hw.cmd_mgr=&sd.cmd_mgr;func.dev.data=&bus;
 pthread_mutex_init(&sd.cmd_mgr.lock,NULL);
 assert(aicwf_sdio_suspend(&func.dev)==-EINVAL && !detached);
 caps=1;pm_ret=-EIO;
 assert(aicwf_sdio_suspend(&func.dev)==-EIO && !detached && !sd.is_bus_suspend);
 pm_ret=0;assert(!aicwf_sdio_suspend(&func.dev) && detached && sd.is_bus_suspend);
 fw_wifi_power_on=0;sd.is_bus_suspend=0;
 int faults[]={20,10,21,11},errors[]={-EAGAIN,-EIO,-EIO,-EPROTO};
 for(int i=0;i<4;i++){
  fault=faults[i];bus.state=BUS_UP_ST;bus.busirq_trgg=0;
  assert(rwnx_open(&net)==errors[i] && !reset);
  assert(!armed && !cookie && bus.state==BUS_HOLD_ST && power_off==i+1);
 }
 sd.stopping=1;assert(rwnx_open(&net)==-ESHUTDOWN);
}
''')

    def test_bsp_timeout_probe_upload_and_exit(self):
        run_c(BASE + BUS + irq_code(BSP) + r'''
#define SDIO_VENDOR_ID_AIC8801 0
#define SDIO_DEVICE_ID_AIC8801 0
#define SDIO_DEVICE_ID_AIC8801_FUNC2 0
#define SDIO_VENDOR_ID_AIC8800DC 0
#define SDIO_DEVICE_ID_AIC8800DC 0
#define SDIO_VENDOR_ID_AIC8800D80 0
#define SDIO_DEVICE_ID_AIC8800D80 0
#define SDIO_DEVICE_ID_AIC8800D80_FUNC2 0
static struct aic_sdio_dev *aicbsp_sdiodev;
static struct sdio_func second={.num=2,.card=&card};
static bool bsp_registered,bsp_sdio_ready,aicbsp_load_fw_in_fdrv;
static int bsp_probe_error,unregs,signals,releases,platform_gone;
#define up(s) (++signals)
#define down_timeout(s,t) (signals?0:-ETIME)
#define aicbsp_platform_init(s) 0
#define aicbsp_get_drvdata(d) (aicbsp_sdiodev->bus_if)
static void aicwf_sdio_release(struct aic_sdio_dev *sd){
 assert(!cookie && sd->bus_if->busirq_thread);
 sd->bus_if->busirq_thread=NULL;releases++;
}
static int aicwf_sdio_bus_init(struct aic_sdio_dev *sd){
 sd->bus_if->busirq_thread=sd;
 if(fault==5){aicwf_sdio_release(sd);return -ENOMEM;}
 return 0;
}
#define aicbsp_upload_fw(d) (fault==11?-EIO:0)
''' + function(BSP,'static int aicbsp_sdio_probe(') +
              function(BSP,'static void aicbsp_sdio_remove(') +
              function(BSP.parent/'aic_bsp_driver.c','int aicbsp_driver_fw_init(') + r'''
static int reg(void){
 signals=0;
 if(fault==18)return -EBUSY;
 if(fault!=19)aicbsp_sdio_probe(&second,NULL);
 return 0;
}
#define sdio_register_driver(d) reg()
#define sdio_unregister_driver(d) do {assert(!platform_gone);unregs++;if(aicbsp_sdiodev)aicbsp_sdio_remove(&second);}while(0)
#define mutex_lock(p)
#define mutex_unlock(p)
#define mutex_destroy(p)
#define sysfs_remove_group(...)
#define platform_device_del(p) do {assert(!bsp_registered);platform_gone++;}while(0)
#define platform_driver_unregister(p)
#define aicbsp_resv_mem_deinit()
#define __exit
void aicbsp_sdio_exit(void);
''' + section(BSP,'int aicbsp_sdio_init(void)\n{','void aicbsp_sdio_release(') +
              function(BSP.parent/'aic_bsp_main.c','static void __exit aicbsp_exit(') + r'''
int main(void){
 card.sdio_func[0]=&func;card.sdio_func[1]=&second;
 fault=18;assert(aicbsp_sdio_init()==-EBUSY && !unregs);
 int faults[]={19,1,5,7,9,10},errors[]={-ETIME,-EIO,-ENOMEM,-EPROBE_DEFER,-EBUSY,-EIO};
 for(int i=0;i<6;i++){
  fault=faults[i];assert(aicbsp_sdio_init()==errors[i]);aicbsp_sdio_exit();
  assert(!bsp_registered && !aicbsp_sdiodev && !bsp_sdio_ready && !func.dev.data);
  assert(!allocs && !cookie && !armed && unregs==i+1 && !host.caps);
 }
 assert(releases==4);
 fault=11;assert(!aicbsp_sdio_init() && armed && bsp_sdio_ready);
 func.irq_handler=aicwf_sdio_hal_irqhandler;
 assert(aicbsp_driver_fw_init(aicbsp_sdiodev)==-EIO && !func.irq_handler && !cookie && !armed);
 aicbsp_sdio_exit();
 fault=0;assert(!aicbsp_sdio_init() && bsp_registered && armed);
 assert(aicbsp_sdio_init()==-EBUSY);
 aicbsp_exit();aicbsp_sdio_exit();
 assert(unregs==8 && !bsp_registered && !allocs && !bsp_sdio_ready && platform_gone==1);
 assert(!aicbsp_sdiodev && !func.dev.data && !armed && !cookie && requests==frees);
}
''')

    def test_bsp_recovery_preserves_bus_hold_on_failure(self):
        run_c(BASE + BUS + irq_code(BSP) + r'''
static struct aic_sdio_dev *aicbsp_sdiodev;
#define aicbsp_get_drvdata(d) (aicbsp_sdiodev->bus_if)
#define mmc_send_io_op_cond(...) 0
#define mmc_send_relative_addr(...) 0
#define mmc_select_card(...) 0
#define sdio_enable_wide(...) 1
#define mmc_execute_tuning(...) (fault==23?-EIO:0)
#define sdio_claim_irq(f,h) (fault==24?-EBUSY:((f)->irq_handler=(h),0))
#define aicwf_sdio_hal_irqhandler_func2 aicwf_sdio_hal_irqhandler
#define sdio_f0_writeb(f,v,r,p) (*(p)=fault==25?-EIO:0)
#define aicwf_sdio_writeb_func2(...) 0
#undef aicwf_sdio_writeb
#define aicwf_sdio_writeb(...) (fault==26?-EIO:0)
''' + function(BSP,'static int aicwf_sdio_bus_start(') +
              function(BSP,'static int do_bsp_sdio_recovery(void)\n{') + r'''
int main(void){
 struct aicwf_bus bus={.state=BUS_HOLD_ST,.busirq_thread=&bus};
 struct aic_sdio_dev sd={.func=&func,.dev=&func.dev,.bus_if=&bus,.chipid=5,.oob_enable=1};
 aicbsp_sdiodev=bus.bus_priv.sdio=&sd;
 func.dev.data=&host;
 int faults[]={1,7,10,23,24,25,26};
 for(int i=0;i<ARRAY_SIZE(faults);i++){
  fault=faults[i];bus.busirq_trgg=0;
  assert(do_bsp_sdio_recovery()<0 && bus.state==BUS_HOLD_ST && func.dev.data==&host);
  assert(!func.irq_handler && !cookie && !armed && frees==requests);
 }
 fault=0;bus.busirq_trgg=0;
 assert(!do_bsp_sdio_recovery() && bus.state==BUS_UP_ST && armed);
 assert(func.irq_handler && func.dev.data==&host);
 rwnx_unregister_hostwake_irq(sd.dev);sdio_release_irq(sd.func);
}
''')

    def test_command_shutdown_drains_pending_once(self):
        run_c(command_code() + r'''
#define wait_event(q,c) assert(c)
#define cancel_work_sync(w) ((void)0)
''' + function(CMD,'void rwnx_cmd_mgr_stop(') + r'''
int main(void){
 init();
 struct rwnx_cmd_mgr *mgr=&sd.cmd_mgr;
 struct rwnx_d80x2_reply out={0};
 struct rwnx_cmd *running=begin(&out);
 struct lmac_msg *m=calloc(1,sizeof(*m));
 assert(!rwnx_send_msg1(&hw,m->param,1,1,NULL,true));
 assert(mgr->queue_sz==2 && cmd_array[1].used && !freed);
 rwnx_cmd_mgr_stop(mgr);
 assert(mgr->queue_sz==1 && !cmd_array[1].used && freed==1 && running->complete==1);
 assert(cmd_mgr_finish(mgr,running)==-ESHUTDOWN);
 assert(!mgr->queue_sz && !running->used && list_empty(&mgr->cmds));
 assert(send_one()==-ESHUTDOWN && freed==2 && !awake);
}
''')

    def test_fdrv_registration_error_does_not_unregister(self):
        run_c(probe_code() + r'''
#define sdio_register_driver(d) (-EBUSY)
''' + function(SDIO, 'void aicwf_sdio_register(void)') + r'''
int main(void){
 aicwf_sdio_register();
 assert(rwnx_driver_err==-EBUSY && hostif_register_done==1 && !sdio_registered);
 aicwf_sdio_exit();
 assert(!unregistered && !g_rwnx_plat && !fdrv_sdio_ready);
}
''')


if __name__ == '__main__':
    unittest.main()
