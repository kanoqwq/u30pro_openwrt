/* Host MMIO/DMA fixture for the actual SIPA receive-buffer producers. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stddef.h>
typedef uint32_t u32;
typedef unsigned long long u64;
#define READ_ONCE(x) __atomic_load_n(&(x),__ATOMIC_RELAXED)
#define WRITE_ONCE(x,v) __atomic_store_n(&(x),v,__ATOMIC_RELAXED)
#define spin_lock_irqsave(p,f) do { (f)=0; spin_lock_bh(p); } while(0)
#define spin_unlock_irqrestore(p,f) do { (void)(f); spin_unlock_bh(p); } while(0)
typedef uintptr_t dma_addr_t;
#include <pthread.h>
#include <stdatomic.h>
#include <sched.h>
typedef atomic_int atomic_t;
enum sipa_cmn_fifo_index { SIPA_FIFO_MAP0_OUT, SIPA_FIFO_MAP7_OUT, SIPA_FIFO_MAX };
#define atomic_read(p) atomic_load(p)
#define atomic_read_acquire(p) atomic_load_explicit(p,memory_order_acquire)
#define atomic_inc(p) atomic_fetch_add(p,1)
#define atomic_sub(n,p) atomic_fetch_sub(p,n)
#define atomic_set(p,n) atomic_store(p,n)
#define atomic_dec_and_test(p) (atomic_fetch_sub(p,1)==1)
#define smp_store_release(p,v) __atomic_store_n(p,v,__ATOMIC_RELEASE)
#define smp_load_acquire(p) __atomic_load_n(p,__ATOMIC_ACQUIRE)
#define spin_lock_init(p) pthread_mutex_init(p,NULL)
#define spin_lock_bh(p) pthread_mutex_lock(p)
#define spin_unlock_bh(p) pthread_mutex_unlock(p)
#define min_t(t,a,b) ((t)(a)<(t)(b)?(t)(a):(t)(b))
#define is_power_of_2(n) ((n) && !((n)&((n)-1)))
#define SIPA_RECV_QUEUES_MAX 2
#define SIPA_RECV_CMN_FIFO_NUM 2
#define EXPORT_SYMBOL_GPL(x)
#define PAGE_SIZE 4096
#define U16_MAX UINT16_MAX
#define SIPA_THREAD_SUSPEND 1
#define sipa_sender_prepare_suspend(sender) 0
#define sipa_sender_prepare_resume(sender) ((void)0)
#define get_order(n) 4
#define dma_wmb() atomic_thread_fence(memory_order_release)
#define PTR_MASK(n) (2*(n)-1)
struct skb_shared_info { unsigned dataref; char payload[303]; };
#define SKB_DATA_ALIGN(x) (((x)+63)&~63U)
#define SKB_WITH_OVERHEAD(n) ((n)-SKB_DATA_ALIGN(sizeof(struct skb_shared_info)))
#define GFP_KERNEL 0
#define GFP_NOWAIT 0
#define DMA_FROM_DEVICE 1
#define DMA_TO_DEVICE 2
#define DMA_BIDIRECTIONAL 3
#define NET_SKB_PAD 32
#define pr_err(...) ((void)0)
static unsigned reports, resume_logs;
#define dev_err(d,fmt,...) do { if (0) printf(fmt, ##__VA_ARGS__); \
 if (strstr(fmt,"requires FIFO reset")) ++reports; } while (0)
#define dev_info(...) ((void)0)
#define smp_wmb() ((void)0)
#define CHECKSUM_UNNECESSARY 1
#define CHECKSUM_NONE 0
#define time_after(a,b) 0
#define msecs_to_jiffies(n) (n)
#define pm_wakeup_dev_event(d,n,x) ((void)0)
#define smp_processor_id() 0
#define dev_warn(...) ((void)0)
static int errors,warnings;
#define dev_err_ratelimited(d,fmt,...) do { if (0) printf(fmt, ##__VA_ARGS__); \
 if (strstr(fmt,"RX fault still latched")) ++resume_logs; else ++errors; } while (0)
#define dev_warn_ratelimited(...) (++warnings)
#define unlikely(x) (x)
static atomic_t *concurrent_rx;

struct page { int refs, index; };
struct sk_buff { void *dev, *head; struct page *page; bool freed; unsigned len,pad,ip_summed; };
struct list_head { struct list_head *next,*prev; };
#define container_of(p,t,m) ((t *)((char *)(p)-offsetof(t,m)))
#define list_for_each_entry_safe(p,n,h,m) \
 for(p=container_of((h)->next,typeof(*p),m),n=container_of((p)->m.next,typeof(*p),m); \
     &(p)->m!=(h);p=n,n=container_of((n)->m.next,typeof(*n),m))
#define list_for_each_entry(p,h,m) \
 for(p=container_of((h)->next,typeof(*p),m);&(p)->m!=(h);p=container_of((p)->m.next,typeof(*p),m))
static void list_del(struct list_head *p) {p->next->prev=p->prev;p->prev->next=p->next;}
static void list_add_tail(struct list_head *p,struct list_head *h) {
 p->next=h;p->prev=h->prev;h->prev->next=p;h->prev=p;
}
struct sipa_recv_mem_list { void *virt; dma_addr_t dma_addr; struct page *page; struct list_head list; unsigned size; };
#define INIT_LIST_HEAD(h) ((h)->next=(h)->prev=(h))
static void list_move_tail(struct list_head *p,struct list_head *h) {list_del(p);list_add_tail(p,h);}
struct sipa_skb_dma_addr_pair { struct sk_buff *skb; dma_addr_t dma_addr; bool need_unmap; };
/* RX_TYPES */
struct sipa_node_desc_tag { dma_addr_t address; unsigned offset,length,checksum,net_id,src,dst,err_code; };
struct sipa_endpoint { bool connected; int id; struct { int idx; struct { u32 fifo_depth; } rx_fifo; } recv_fifo; };
struct device { void *pm_domain; };
struct sipa_skb_receiver {
 struct device *dev; struct sipa_endpoint *ep; struct sipa_skb_array *fill_array[2];
 unsigned alloc_skb_cnt,rsvd,tx_danger_cnt; atomic_t active,idle,fill_recv_waitq;
 pthread_mutex_t lock; bool suspended; void *fill_recv_thread;
};
struct sipa_comm_fifo_params {
 int tx_intr_delay_us,tx_intr_threshold,flowctrl_in_tx_full,flow_ctrl_cfg,flow_ctrl_irq_mode;
 int rx_enter_flowctrl_watermark,rx_leave_flowctrl_watermark,tx_enter_flowctrl_watermark,tx_leave_flowctrl_watermark;
};
enum sipa_hal_evt_type { SIPA_RECV_WARN_EVT=1 };
enum { flow_ctrl_rx_empty,enter_exit_flow_ctrl };
struct sipa_open_fifo_param { bool open_flag; int attr,ext_attr,force_sw_intr,cb,priv; };
struct sipa_cmn_fifo_cfg_tag {
 struct { u32 depth,wr,rd,fifo_base_addr_l,fifo_base_addr_h; bool in_iram; void *virt_addr; } rx_fifo,tx_fifo;
 const char *fifo_name;
 bool state; void *fifo_reg_base;
};
struct sipa_plat_drv_cfg {
 struct device *dev; struct sipa_skb_receiver *receiver; int multi_intr[2],fifo_rate[2];
 u32 suspend_stage,enable_cnt;
 bool power_flag,hrtimer_eb;
 pthread_mutex_t enable_lock;
 struct sipa_endpoint *eps[2];
 struct sipa_open_fifo_param fifo_param[2];
 struct sipa_cmn_fifo_cfg_tag cmn_fifo_cfg[2];
 struct {
  int (*add_rx_fifo_wptr)(enum sipa_cmn_fifo_index,struct sipa_cmn_fifo_cfg_tag *,u32);
  int (*get_tx_depth)(int,struct sipa_cmn_fifo_cfg_tag *);
  void *(*get_tx_node_rptr)(enum sipa_cmn_fifo_index,struct sipa_cmn_fifo_cfg_tag *,u32);
  int (*get_rx_ptr)(int,struct sipa_cmn_fifo_cfg_tag *,u32 *,u32 *);
  int (*get_tx_ptr)(int,struct sipa_cmn_fifo_cfg_tag *,u32 *,u32 *);
 } fifo_ops;
};
static struct sipa_plat_drv_cfg ipa;
static struct sipa_plat_drv_cfg *sipa_get_ctrl_pointer(void) { return &ipa; }
static void skb_reserve(struct sk_buff *s,unsigned n) { s->pad+=n; }
static void skb_put(struct sk_buff *s,unsigned n) { s->len+=n; }
enum fault { NONE, ALLOC, MAP, DESC, BUILD, FULL, WP, SHORT_SYNC, NO_TX, PAGE, THREAD, INVALID, WRONG_ADDR };
#define skb_tailroom(s) (((s)->page?SKB_WITH_OVERHEAD(2048):2048)-(s)->pad)
#define dev_get_drvdata(d) sipa_get_ctrl_pointer()
#define net_ratelimit() 1
typedef int irqreturn_t;
irqreturn_t sipa_dummy_recv_trigger(unsigned int);
void sipa_dummy_recv_rekick(unsigned int);
#define sipa_backup_open_fifo_params(...) 0
#define sched_setscheduler(t,p,a) ((void)(a))
#define kthread_create(...) (fault==THREAD?(void *)-EAGAIN:(void *)1)
#define IS_ERR(p) ((intptr_t)(p)<0)
#define PTR_ERR(p) ((intptr_t)(p))
#define kthread_stop(p) assert((p)==(void *)1)
#define wake_up_process(p) ((void)0)
#define init_waitqueue_head(p) atomic_init(p,0)
#define wake_up(p) atomic_inc(p)
#define usleep_range(a,b) assert(0)
static bool stop;
#define kthread_should_stop() stop
#define wait_event_interruptible(w,c) do { assert(!(c)); stop=true; assert(c); } while(0)
static atomic_bool waiting;
#define wait_event(w,c) do { atomic_store(&waiting,true); while(!(c)) sched_yield(); } while(0)

static enum fault fault;
static unsigned fail_after;
static struct sk_buff skbs[2048];
static char storage[2048][2048];
static struct sipa_node_desc_tag rx_nodes[2][2048],tx_nodes[2][2048];
#define descriptors rx_nodes[0]
static struct page pages[2];
#define first_page pages[0]
static unsigned page_calls,returned,devm_calls;
static bool stopped[2],empty[2],lost[2];
static unsigned hw_rp,wp_calls,stop_calls[2],start_calls[2],syncs;
static int fail_stop=-1,fail_start=-1;
static bool reject_rp,arrive,r3p0_flush;
static u32 rx_filled[2];
struct regs {u32 wp,rd,filled,init;};
static struct regs regbank[2];
static atomic_bool gap,release_gap;
static int scenario;
static void block_at_gap(void) {
 atomic_store(&gap,true);
 while(!atomic_load(&release_gap))sched_yield();
}
static bool mapped[2048];
static bool device_owned[64];
static unsigned allocations,frees,mappings,unmappings,published;
static unsigned alloc_calls,map_calls,descriptor_calls,build_calls;
static bool reject(enum fault f,unsigned call) {return fault==f && call==fail_after;}
static void *managed[16];
static void *devm_kzalloc(void *dev,size_t n,int flags) {
 unsigned i=devm_calls++;
 assert(i<16);
 return reject(ALLOC,i)?NULL:(managed[i]=calloc(1,n));
}
#define devm_kcalloc(d,n,z,f) devm_kzalloc(d,(n)*(z),f)
#define devm_kfree(d,p) ((void)0)
static struct page *dev_alloc_pages(int order) {
 unsigned i=page_calls++;assert(i<2 && order==4);
 if(reject(PAGE,i))return NULL;
 pages[i]=(struct page){1,i};return &pages[i];
}
#define page_to_virt(p) storage[(p)->index*32]
static void put_page(struct page *p) { assert(p->refs==1);--p->refs;++returned; }
#define __free_pages(p,o) put_page(p)
static struct sk_buff *__dev_alloc_skb(unsigned n,int flags) {
 if(reject(ALLOC,alloc_calls++))return NULL;
 assert(allocations<2048);struct sk_buff *s=&skbs[allocations];
 if(scenario==12 && !allocations)block_at_gap();
 s->head=storage[allocations++];s->pad=NET_SKB_PAD;return s;
}
static struct sk_buff *build_skb(void *p,unsigned n) {
 assert(n==2048);
 unsigned slot=((char *)p-(char *)storage)/2048;
 assert(slot<64 && !device_owned[slot]);
 if(reject(BUILD,build_calls++))return NULL;
 assert(allocations<128);struct sk_buff *s=&skbs[allocations++];
 s->head=p;s->page=&pages[slot/32];
 memset((char *)p+SKB_WITH_OVERHEAD(n),0xa5,n-SKB_WITH_OVERHEAD(n));
 return s;
}
static dma_addr_t dma_map_single(void *dev,void *p,unsigned n,int direction) {
 if(direction==DMA_BIDIRECTIONAL) {
    assert(n==65536);
    if(reject(MAP,map_calls++))return 0;
    ++mappings;
    return 0x100000+((char *)p-(char *)storage);
 }
 assert(n==2048 && direction==DMA_FROM_DEVICE);
 if(reject(MAP,map_calls++))return 0;
 unsigned i=allocations-1;assert(!mapped[i]);mapped[i]=true;++mappings;
 return (i+1)*2048;
}
static int dma_mapping_error(void *dev,dma_addr_t a) {return a==0;}
static void dma_unmap_single(void *dev,dma_addr_t a,unsigned n,int direction) {
 if(direction==DMA_BIDIRECTIONAL) {
    assert(n==65536 && pages[(a-0x100000)/n].refs==1);++unmappings;return;
 }
 assert(n==2048 && direction==DMA_FROM_DEVICE);
 unsigned i=a/2048-1;assert(i<128 && mapped[i]);mapped[i]=false;++unmappings;
}
static void dev_kfree_skb_any(struct sk_buff *s) {
 assert(s && !s->freed);s->freed=true;++frees;
 if(s->page){
    unsigned slot=((char *)s->head-(char *)storage)/2048;
    assert(!device_owned[slot]);assert(s->page->refs>1);--s->page->refs;
 }
}
#define __iomem
#define IPA_COMMON_RX_FIFO_WR offsetof(struct regs,wp)
#define IPA_COMMON_TX_FIFO_RD offsetof(struct regs,rd)
#define IPA_COMMON_TX_FIFO_DEPTH offsetof(struct regs,filled)
#define IPA_COMMON_TX_FIFO_WR_INIT offsetof(struct regs,init)
#define BIT(i) (1U<<(i))
#define IPA_STI_64BIT(lo,hi) ((u64)(lo)|((u64)(hi)<<32))
#define readl_relaxed(addr) (*(u32 *)(addr))
static void writel_relaxed(u32 value,void *addr) {
 for(int i=0;i<2;i++) {
    struct regs *b=&regbank[i];
    if(addr==&b->rd) {
       if(reject_rp)return;
       unsigned delta=((value>>16)-(b->rd>>16))&PTR_MASK(ipa.cmn_fifo_cfg[i].tx_fifo.depth);
       assert(delta<=b->filled);
       hw_rp+=delta;b->filled-=delta;b->rd=value;empty[i]=!b->filled;
       return;
    }
    if(addr==&b->init){b->init=value;return;}
    if(addr!=&b->wp)continue;
    ++wp_calls;
    if(fault==WP)return;
    published+=((value>>16)-(b->wp>>16))&PTR_MASK(ipa.cmn_fifo_cfg[i].rx_fifo.depth);
    b->wp=value;
    if(concurrent_rx){*concurrent_rx+=7;concurrent_rx=NULL;}
    return;
 }
 assert(0);
}
static int get_rx_ptr(int i,struct sipa_cmn_fifo_cfg_tag *cfg,u32 *wp,u32 *rp) {
 assert(ipa.enable_cnt);*wp=regbank[i].wp>>16;*rp=cfg[i].rx_fifo.rd;return 0;
}
static int get_tx_ptr(int i,struct sipa_cmn_fifo_cfg_tag *cfg,u32 *wp,u32 *rp) {
 assert(ipa.enable_cnt);*wp=cfg[i].tx_fifo.wr;*rp=regbank[i].rd>>16;return 0;
}
static int sipa_hal_get_cmn_fifo_filled_depth(void *d,int i,u32 *rx,u32 *tx) {
 assert(ipa.enable_cnt);*rx=rx_filled[i];*tx=regbank[i].filled;return 0;
}
static void *ipa_cmn_fifo_phy_get_rx_node_wptr(enum sipa_cmn_fifo_index,struct sipa_cmn_fifo_cfg_tag *,u32);
static void *ipa_cmn_fifo_phy_get_tx_node_rptr(enum sipa_cmn_fifo_index,struct sipa_cmn_fifo_cfg_tag *,u32);
static int ipa_cmn_fifo_phy_add_tx_fifo_rptr(enum sipa_cmn_fifo_index,struct sipa_cmn_fifo_cfg_tag *,u32);
static int ipa_sync_pkt_from_tx_fifo(struct device *,struct sipa_cmn_fifo_cfg_tag *,u32);
static int ipa_sync_pkt_to_rx_fifo(struct device *,struct sipa_cmn_fifo_cfg_tag *,u32);
static struct sipa_node_desc_tag *sipa_hal_get_rx_node_wptr(void *dev,int id,unsigned i) {
 if(reject(DESC,descriptor_calls++))return NULL;
 assert(i<ipa.cmn_fifo_cfg[id].rx_fifo.depth);
 return ipa_cmn_fifo_phy_get_rx_node_wptr(id,ipa.cmn_fifo_cfg,i);
}
static bool sipa_hal_get_tx_fifo_empty_status(void *dev,int id) {
 if(arrive && !id){arrive=false;return true;}
 return empty[id];
}
static void *get_tx(enum sipa_cmn_fifo_index id,struct sipa_cmn_fifo_cfg_tag *cfg,u32 i) {
 return fault==NO_TX?NULL:ipa_cmn_fifo_phy_get_tx_node_rptr(id,cfg,i);
}
static int sipa_hal_add_tx_fifo_rptr(void *dev,int id,unsigned n) {
 return ipa_cmn_fifo_phy_add_tx_fifo_rptr(id,ipa.cmn_fifo_cfg,n);
}
static int sipa_hal_sync_node_from_tx_fifo(struct device *dev,int id,u32 n) {
 if(scenario==21 && ++syncs==fail_after)tx_nodes[id][0].src=4;
 return ipa_sync_pkt_from_tx_fifo(dev,&ipa.cmn_fifo_cfg[id],n);
}
static int sipa_hal_sync_node_to_rx_fifo(struct device *d,int id,int n) {
 return fault==SHORT_SYNC?n-1:ipa_sync_pkt_to_rx_fifo(d,&ipa.cmn_fifo_cfg[id],n);
}
static int sipa_hal_cmn_fifo_stop_recv(void *dev,int id,bool value) {
 assert(ipa.enable_cnt);
 if(value){
    stop_calls[id]++;
    if(r3p0_flush && id<2){
       struct sipa_skb_array *q=ipa.receiver->fill_array[id];
       if(q && q->rp!=q->wp){
          u32 slot=q->rp&(q->depth-1);
          tx_nodes[id][0]=(struct sipa_node_desc_tag){.address=q->array[slot].dma_addr,.length=1664,.src=0};
          empty[id]=false;regbank[id].filled=1;
       }
    }
    if(id==fail_stop)return -EIO;
 }else{
    start_calls[id]++;
    if(id==fail_start)return -EIO;
 }
 stopped[id]=value;return 0;
}
static int get_tx_depth(int id,struct sipa_cmn_fifo_cfg_tag *cfg) {return lost[id]?0:32;}
static int sipa_hal_open_cmn_fifo(void *dev,int id,int a,int b,int c,int d,int e) {
 ipa.cmn_fifo_cfg[id].state=true;
 ipa.cmn_fifo_cfg[id].rx_fifo.wr=ipa.cmn_fifo_cfg[id].tx_fifo.rd=0;
 regbank[id]=(struct regs){0};empty[id]=true;
 lost[id]=false;stopped[id]=true;
 return 0;
}
struct napi_struct {int done;unsigned long state;};
struct sipa_dummy_ring {struct napi_struct napi;int fifoid;void *ndev;u64 last_irq_trigger;};
struct net_device_stats {int rx_errors,rx_dropped;};
struct sipa_dummy {struct net_device_stats stats;struct sipa_dummy_ring rings[2];};
static struct sipa_dummy dummy_instance,*dummy_dev=&dummy_instance;
struct sipa_eth {int gro_enable;};
struct sipa_usb {int gro_enable;};
static struct sipa_eth eth;
enum {SIPA_TERM_USB=1,SIPA_TERM_WIFI1,SIPA_TERM_WIFI2,SIPA_TERM_CP0,SIPA_TERM_CP1,SIPA_TERM_VCP};
#define sipa_dummy_get_real_ndev(d,s,n,i) ((s)->dev=&eth,0)
#define sipa_dummy_prepare_skb(...) ((void)0)
#define sipa_dummy_update_stats(...) ((void)0)
#define napi_gro_receive(n,s) dev_kfree_skb_any(s)
#define netif_receive_skb(s) dev_kfree_skb_any(s)
#define netdev_priv(p) (p)
#define napi_complete(n) ((n)->state=0,++(n)->done)
#define napi_schedule(n) ((n)->state=1)
#define test_bit(i,p) (*(p)&BIT(i))
#define NAPI_STATE_SCHED 0
#define IRQ_NONE 0
#define IRQ_HANDLED 1
#define __ratelimit(p) 1
static u64 ticks;
#define ktime_get_boottime() (++ticks)
#define sipa_dummy_set_bootts(...) ((void)0)
#define sipa_nic_switch_core(i) ((void)0)
#define sipa_nic_sync_recv_pkts(b,c) ipa_sync_pkt_from_tx_fifo(ipa.dev,&ipa.cmn_fifo_cfg[c],b)
#define sipa_nic_check_recv_queue_empty(i) empty[i]
static int sipa_nic_add_tx_fifo_rptr(int n,int chan) {
 int ret=sipa_hal_add_tx_fifo_rptr(ipa.dev,chan,n);
 if(scenario==11)block_at_gap();
 return ret;
}
static void sipa_nic_update_need_fill_cnt(int n,int chan) {
 atomic_fetch_add(&ipa.receiver->fill_array[chan]->need_fill_cnt,n);
}
static int page_ref_count(struct page *p) {return p->refs;}
static void page_ref_inc(struct page *p) {++p->refs;}
static void dma_sync_single_range_for_cpu(void *d,dma_addr_t a,int o,unsigned n,int dir) {
 assert(dir==DMA_BIDIRECTIONAL && n==2048);
 unsigned slot=(a-0x100000+o)/2048;assert(slot<64);device_owned[slot]=false;
}
static void dma_sync_single_range_for_device(void *d,dma_addr_t a,int o,unsigned n,int dir) {
 assert(dir==DMA_BIDIRECTIONAL && n==2048);
 unsigned slot=(a-0x100000+o)/2048;
 assert(slot<64 && !device_owned[slot]);device_owned[slot]=true;
}

static unsigned rx_ranges,tx_ranges;
static void dma_sync_single_for_cpu(void *d,dma_addr_t a,unsigned n,int dir) {
 if(dir==DMA_BIDIRECTIONAL){dma_sync_single_range_for_cpu(d,a,0,n,dir);return;}
 assert(dir==DMA_FROM_DEVICE);
 assert(a+n<=ipa.cmn_fifo_cfg[0].tx_fifo.depth*sizeof(*descriptors));tx_ranges++;
}
static void dma_sync_single_for_device(void *d,dma_addr_t a,unsigned n,int dir) {
 assert(dir==DMA_TO_DEVICE);
 assert(a+n<=ipa.cmn_fifo_cfg[0].rx_fifo.depth*sizeof(*descriptors));rx_ranges++;
}
#define SIPA_EP_SUSPEND 2
#define SIPA_BACKUP_SUSPEND 4
#define SIPA_EB_SUSPEND 8
#define SIPA_FORCE_SUSPEND 16
#define SIPA_ACTION_SUSPEND 32
#define SIPA_EP_USB 0
#define SIPA_EP_WIFI 1
#define mutex_lock(...) ((void)0)
#define mutex_unlock(...) ((void)0)
#define pm_runtime_get_sync(...) 0
#define pm_runtime_put(...) ((void)0)
#define sipa_clk_resume(...) ((void)0)
#define sipa_set_enabled(...) ((void)0)
#define sipa_hal_get_pause_status() 0
#define sipa_hal_get_resume_status() 0
#define sipa_hal_resume_fifo_node(...) ((void)0)
#define sipa_hal_resume_glb_reg_cfg(...) ((void)0)
#define sipa_hal_ctrl_ipa_action(...) ((void)0)
#define hrtimer_start(...) ((void)0)
static int grants;
#define sipa_rm_notify_completion(...) (++grants)
struct seq_file {void *private;char text[2048];};
#define seq_printf(s,...) snprintf((s)->text+strlen((s)->text),sizeof((s)->text)-strlen((s)->text),__VA_ARGS__)
#define seq_puts(s,t) seq_printf(s,"%s",t)
/* PRODUCTION_FUNCTIONS */

#define ring dummy_instance.rings[0]
static void *worker(void *arg) {
 if(scenario==11)assert(sipa_dummy_rx_poll(&ring.napi,64)==1);
 else assert(sipa_fill_free_fifo(ipa.receiver,0,1)==(fault==WP?-EIO:0));
 return NULL;
}

static int suspend_rc;
static void *suspend_worker(void *arg) {
 suspend_rc=sipa_receiver_prepare_suspend(ipa.receiver);
 return NULL;
}

static void interleave(struct sipa_skb_receiver *r,struct sipa_skb_array *a) {
 pthread_t poll,suspend;
 a->depth=32;
 if(scenario==11) {
    a->need_fill_cnt=32;
    assert(!sipa_fill_free_node_by_alloc_skb(r,0));
    tx_nodes[0][0]=descriptors[0];tx_nodes[0][0].src=4;tx_nodes[0][0].length=64;
    regbank[0].filled=1;
 } else {
    first_page.refs=2;a->need_fill_cnt=32;empty[0]=true;
 }
 assert(!pthread_create(&poll,NULL,worker,NULL));
 while(!atomic_load(&gap))sched_yield();
 assert(r->active==1);
 if(scenario==11)assert(hw_rp==1 && !a->need_fill_cnt && empty[0]);
 assert(!pthread_create(&suspend,NULL,suspend_worker,NULL));
 while(!atomic_load(&waiting))sched_yield();
 assert(!sipa_rx_enter(r,0) && !sipa_rx_enter(r,1));
 assert(!stopped[0] && sipa_ap_suspend(ipa.dev)==-EAGAIN);
 atomic_store(&release_gap,true);
 assert(!pthread_join(poll,NULL));assert(!pthread_join(suspend,NULL));
 assert(!r->active);
 if(fault==WP) {
    assert(suspend_rc==-EAGAIN && stopped[0] && a->needs_reset && a->need_fill_cnt==32);
 } else {
    assert(!suspend_rc && r->suspended && !stop_calls[0] && !stop_calls[1] && !start_calls[0] && !start_calls[1]);
    assert(!sipa_ap_suspend(ipa.dev));
    assert(a->wp-a->rp==32 && !a->need_fill_cnt);
    assert(!sipa_receiver_prepare_resume(r));
    assert(!r->suspended && !stopped[0] && !stopped[1]);
    empty[1]=false;
    assert(sipa_receiver_prepare_suspend(r)==-EAGAIN && !r->suspended);
 }
}

static void check_tail(struct sipa_node_desc_tag *desc,struct sk_buff *skb) {
 unsigned end=2048-SKB_DATA_ALIGN(sizeof(struct skb_shared_info));
 assert(desc->offset==NET_SKB_PAD && desc->length==end-NET_SKB_PAD);
 unsigned char *head=skb->head;
 memset(head+desc->offset,0x56,desc->length);
 for(unsigned i=end;i<2048;i++)assert(head[i]==0xa5);
}

static void lifecycle(struct sipa_endpoint *ep) {
 struct sipa_skb_receiver *r=NULL;
 ep->recv_fifo.rx_fifo.fifo_depth=32;
 enum fault injected=fault;
 if(scenario==10)fault=NONE;
 int rc=sipa_create_skb_receiver(&ipa,ep,&r);
 fault=injected;
 if(scenario==9) {
    assert(rc==(fault==THREAD?-EAGAIN:fault==MAP||fault==DESC?-EIO:-ENOMEM));
    assert(!r && !published && !wp_calls && allocations==frees && mappings==unmappings);
    assert(returned==page_calls-(fault==PAGE));
    for(int i=0;i<2;i++)assert(!pages[i].refs);
 } else {
    assert(!rc && r && r->suspended && !published && !wp_calls);
    ipa.receiver=r;
    struct sipa_skb_array *q=r->fill_array[0],*other=r->fill_array[1];
    assert(q->need_fill_cnt==32 && other->need_fill_cnt==32);
    for(int i=0;i<2;i++)ipa.fifo_param[i].open_flag=true;
    if(fault==BUILD) {
       /* Emulate an incomplete queue at reopen, independent of init unwind. */
       --q->wp;
    }
    rc=sipa_hal_resume_cmn_fifo(ipa.dev);
    if(fault) {
       assert(rc==-EIO && !published && q->needs_reset && stopped[0]);
       assert(q->need_fill_cnt==32 && other->need_fill_cnt==32);
       assert(sipa_receiver_prepare_resume(r)==-EIO && !frees && !unmappings);
       ipa.suspend_stage=SIPA_THREAD_SUSPEND;
       assert(sipa_thread_prepare_suspend(ipa.dev)==-EAGAIN);
       assert(sipa_ap_suspend(ipa.dev)==-EAGAIN);
       /* An intact FIFO must never be retried after ambiguous WP. */
       unsigned calls=wp_calls;
       fault=NONE;
       assert(sipa_hal_resume_cmn_fifo(ipa.dev)==-EIO);
       assert(q->needs_reset && sipa_receiver_prepare_resume(r)==-EIO);
       assert(wp_calls==calls+1 && published==32 && !other->need_fill_cnt);
       if(q->wp==q->depth) {
          lost[0]=true;
          assert(!sipa_hal_resume_cmn_fifo(ipa.dev));
          assert(!q->needs_reset && !q->need_fill_cnt && published==64);
          assert(!sipa_receiver_prepare_resume(r));
       }
    } else {
       assert(!rc && published==64 && !q->need_fill_cnt && !other->need_fill_cnt);
       other->rp=7;other->wp=39;
       q->rp=3;q->wp=35;lost[0]=true;
       assert(!sipa_hal_resume_cmn_fifo(ipa.dev));
       assert(published==96 && q->rp==0 && q->wp==32);
       assert(other->rp==7 && other->wp==39 && !other->need_fill_cnt);
    }
 }
 for(unsigned i=0;i<devm_calls;i++)free(managed[i]);
}

static void complete_nodes(unsigned first,unsigned n) {
 for(unsigned i=0;i<n;i++){
    unsigned j=(first+i)&31;
    tx_nodes[0][j]=rx_nodes[0][j];
    tx_nodes[0][j].src=4;tx_nodes[0][j].length=64;
 }
 regbank[0].filled=n;empty[0]=!n;
 ipa.cmn_fifo_cfg[0].tx_fifo.wr=(first+n)&63;
}

static void regression(struct sipa_skb_receiver *r) {
 struct sipa_skb_array *q=r->fill_array[0],*peer=r->fill_array[1];
 struct sipa_cmn_fifo_cfg_tag *cfg=ipa.cmn_fifo_cfg;
 struct seq_file out={.private=&ipa};
 for(int i=0;i<2;i++){
    struct sipa_skb_array *a=r->fill_array[i];
    a->depth=cfg[i].rx_fifo.depth=32;a->wp=0;a->need_fill_cnt=32;
    assert(!sipa_fill_free_node_by_alloc_skb(r,i));
    cfg[i].state=ipa.fifo_param[i].open_flag=true;empty[i]=true;
 }
 unsigned before=wp_calls;
 switch(scenario){
 case 14:
 case 15:
    q->rp=30;q->wp=62;cfg->tx_fifo.rd=30;cfg->rx_fifo.wr=62;
    regbank[0].rd=30U<<16;regbank[0].wp=62U<<16;
    complete_nodes(30,4);rx_ranges=tx_ranges=0;
    assert(sipa_dummy_rx_poll(&ring.napi,64)==4 && tx_ranges==2);
    assert(q->rp==34 && cfg->tx_fifo.rd==34 && hw_rp==4 && q->need_fill_cnt==4);
    if(scenario==14)break;
    assert(!sipa_fill_free_node_by_alloc_skb(r,0) && rx_ranges==2);
    assert(q->wp==66 && cfg->rx_fifo.wr==2 && !q->need_fill_cnt);
    for(unsigned j=0;j<32;j++)assert(rx_nodes[0][j].address==q->array[j].dma_addr);
    break;
 case 16:
 case 17:
    q->rp=scenario==16?3:UINT32_MAX-1;q->wp=q->rp+32;
    r->suspended=true;lost[0]=true;
    assert(!sipa_hal_resume_cmn_fifo(ipa.dev) && !q->rp && q->wp==32);
    assert(!sipa_receiver_prepare_resume(r));
    complete_nodes(0,32);
    assert(sipa_dummy_rx_poll(&ring.napi,64)==32 && frees==32 && !q->needs_reset);
    break;
 case 18:
    if(fail_after)peer->need_fill_cnt=32;
    else complete_nodes(0,1);
    assert(sipa_receiver_prepare_suspend(r)==-EAGAIN && !r->suspended);
    assert(!stop_calls[0] && !stop_calls[1] && !start_calls[0] && !start_calls[1]);
    if(!fail_after){
       assert(q->last_rekick_trigger && !ring.last_irq_trigger && ring.napi.state);
       sipa_receiver_notify_cb(r,0,0,0);
       assert(ring.last_irq_trigger>q->last_rekick_trigger && q->trigger_already_scheduled==1);
    }
    break;
 case 19:
    if(fail_after==2){
       r3p0_flush=true;r->suspended=true;fail_start=1;fail_stop=0;
       assert(sipa_receiver_prepare_resume(r)==-EIO);
       assert(r->suspended && !stop_calls[0] && !stop_calls[1] && !sipa_receiver_faulted(r));
       assert(empty[0] && empty[1]);
       break;
    }
    r3p0_flush=true;
    if(fail_after==1){
       q->need_fill_cnt=1;fault=ALLOC;fail_after=0;
       assert(sipa_receiver_prepare_suspend(r)==-EAGAIN && !r->suspended);
    }else{
       assert(!sipa_receiver_prepare_suspend(r) && r->suspended);
    }
    assert(!stop_calls[0] && !stop_calls[1] && !start_calls[0] && !start_calls[1]);
    assert(!sipa_receiver_faulted(r));
    break;
 case 20:
    r3p0_flush=true;arrive=true;empty[0]=false;regbank[0].filled=1;
    assert(sipa_receiver_prepare_suspend(r)==-EAGAIN && !r->suspended);
    assert(!stop_calls[0] && !stop_calls[1] && !start_calls[0] && !start_calls[1]);
    assert(q->last_rekick_trigger && !sipa_receiver_faulted(r));
    if(fail_after){
       /* Guard regression: R3P0 STOP_RECV=1 flushes src=0 free descriptors. */
       complete_nodes(0,1);
       sipa_hal_cmn_fifo_stop_recv(ipa.dev,0,true);
       assert(!sipa_dummy_rx_poll(&ring.napi,64) && q->fault.reason==SIPA_RX_FAULT_ZERO_SRC);
       assert(q->fault.expected_dma==q->fault.observed_dma && q->fault.length==1664);
    }
    break;
 case 21:
    complete_nodes(0,1);tx_nodes[0][0].src=0;
    assert(sipa_dummy_rx_poll(&ring.napi,64)==(fail_after==9) && syncs==9);
    if(fail_after==9)assert(!q->needs_reset && q->rp==1);
    else assert(q->fault.reason==SIPA_RX_FAULT_ZERO_SRC && !q->rp && !frees && !hw_rp);
    break;
 case 22:
 case 24:
    complete_nodes(0,4);
    if(scenario==22)tx_nodes[0][2].address++;
    else tx_nodes[0][2].length=2048;
    assert(sipa_dummy_rx_poll(&ring.napi,64)==2);
    assert(q->rp==(scenario==22?2:3) && q->need_fill_cnt==(int)q->rp && hw_rp==q->rp);
    assert(frees==q->rp && q->needs_reset==(scenario==22));
    if(scenario==22)assert(q->fault.index==2 && q->fault.reason==SIPA_RX_FAULT_DMA_MISMATCH);
    break;
 case 23:
    complete_nodes(0,1);tx_nodes[0][0].address=peer->array[0].dma_addr;
    assert(!sipa_dummy_rx_poll(&ring.napi,64));
    assert(q->fault.reason==SIPA_RX_FAULT_DMA_MISMATCH && q->fault.src==4);
    assert(q->fault.observed_dma==q->fault.other_expected_dma &&
           q->fault.observed_dma==peer->array[0].dma_addr);
    assert(q->fault.expected_dma==q->array[0].dma_addr && !q->rp && !peer->rp);
    assert(!frees && !unmappings && !hw_rp && !q->need_fill_cnt);
    sipa_rx_fault(r,0,SIPA_RX_FAULT_TX_RP_FAILED,2,-EINVAL,NULL);
    assert(reports==1 && q->fault.reason==SIPA_RX_FAULT_DMA_MISMATCH);
    assert(!sipa_dummy_rx_poll(&ring.napi,64) && q->fault_skips==2);
    break;
 case 25:
    assert(ipa_phy_update_tx_fifo_rptr(regbank,65536)==-EINVAL);
    assert(ipa_phy_update_tx_fifo_wptr(regbank,65536)==-EINVAL);
    complete_nodes(0,1);reject_rp=true;
    if(fail_after)tx_nodes[0][0].length=2048;
    assert(sipa_dummy_rx_poll(&ring.napi,64)==!fail_after);
    assert(q->fault.reason==SIPA_RX_FAULT_TX_RP_FAILED && !cfg->tx_fifo.rd && !hw_rp);
    break;
 case 26:
    sipa_rx_fault(r,0,SIPA_RX_FAULT_DMA_MISMATCH,0,-EIO,NULL);
    assert(!sipa_resume_work(ipa.dev) && grants==1 && resume_logs==2);
    ipa.suspend_stage=SIPA_EP_SUSPEND;
    assert(!sipa_resume_work(ipa.dev) && grants==2 && resume_logs==4);
    assert(!sipa_resume_for_pam(ipa.dev) && resume_logs==5);
    ipa.suspend_stage=SIPA_THREAD_SUSPEND;
    assert(sipa_resume_work(ipa.dev)==-EIO && grants==2 && q->needs_reset);
    break;
 case 27:
 case 28:
 case 29:
    r->suspended=true;peer->rp=7;peer->wp=39;
    sipa_rx_fault(r,0,SIPA_RX_FAULT_ZERO_SRC,0,-EIO,NULL);
    assert(sipa_hal_resume_cmn_fifo(ipa.dev)==-EIO && wp_calls==before);
    if(scenario==27)break;
    lost[0]=true;
    if(scenario==29){
       --q->wp;
       assert(sipa_hal_resume_cmn_fifo(ipa.dev)==-EIO && wp_calls==before);
       assert(q->needs_reset && q->fault.reason==SIPA_RX_FAULT_ZERO_SRC);
    }else{
       fault=WP;
       assert(sipa_hal_resume_cmn_fifo(ipa.dev)==-EIO && q->needs_reset);
       assert(q->fault.reason==SIPA_RX_FAULT_ZERO_SRC && reports==1);
       fault=NONE;lost[0]=true;
       assert(!sipa_hal_resume_cmn_fifo(ipa.dev) && wp_calls==before+2);
       assert(!q->needs_reset && !q->fault.reason && !q->fault.expected_dma);
       sipa_rx_fault(r,0,SIPA_RX_FAULT_TX_NODE_NULL,0,-EIO,NULL);
       assert(reports==2 && q->fault.reason==SIPA_RX_FAULT_TX_NODE_NULL);
       assert(peer->rp==7 && peer->wp==39 && !peer->needs_reset);
    }
    break;
 case 30:
    rx_filled[0]=8162;rx_filled[1]=8160;regbank[0].filled=62;
    /* Raw register samples are independent of the small backing rings. */
    if(fail_after)ipa.enable_cnt=0;
    sipa_rx_fault(r,0,SIPA_RX_FAULT_ZERO_SRC,0,-EIO,NULL);
    assert(!need_fill_cnt_show(&out,NULL));
    if(fail_after){
       assert(!strstr(out.text,"hw_rx_wp=") && strstr(out.text,"tx filled -1 rx filled -1"));
       assert(!q->fault.enable_cnt && !stop_calls[0]);
    }else{
       assert(strstr(out.text,"need_fill_cnt = 0, tx filled 62 rx filled 8162"));
       assert(strstr(out.text,"need_fill_cnt = 0, tx filled 0 rx filled 8160"));
       assert(strstr(out.text,"needs_reset=1 reason=ZERO_SRC") && strstr(out.text,"hw_rx_wp=32"));
       assert(q->fault.hw.tx_filled==62 && q->fault.hw.rx_filled==8162);
    }
    break;
 default:assert(0);
 }
}

int main(int argc,char **argv) {
 assert(argc==4);scenario=atoi(argv[1]);fault=atoi(argv[2]);fail_after=atoi(argv[3]);
 struct sipa_skb_dma_addr_pair entries[2048]={0}, sibling[32]={0};
 struct sipa_skb_array a={.depth=64,.array=entries},other={.depth=32,.wp=32,.array=sibling};
 struct sipa_endpoint ep={0};struct device dev={0};
 struct sipa_skb_receiver r={.dev=&dev,.ep=&ep,.fill_array={&a,&other}};
 spin_lock_init(&r.lock);ipa.dev=&dev;ipa.receiver=&r;
 ipa.fifo_ops.add_rx_fifo_wptr=ipa_cmn_fifo_phy_add_rx_fifo_wptr;
 ipa.fifo_ops.get_tx_node_rptr=get_tx;
 ipa.fifo_ops.get_tx_depth=get_tx_depth;
 ipa.fifo_ops.get_rx_ptr=get_rx_ptr;ipa.fifo_ops.get_tx_ptr=get_tx_ptr;
 spin_lock_init(&ipa.enable_lock);ipa.enable_cnt=1;
 for(int i=0;i<2;i++) {
    ipa.cmn_fifo_cfg[i].fifo_reg_base=&regbank[i];
    ipa.cmn_fifo_cfg[i].fifo_name=i?"map1":"map0";
    ipa.cmn_fifo_cfg[i].rx_fifo.virt_addr=rx_nodes[i];
    ipa.cmn_fifo_cfg[i].tx_fifo.virt_addr=tx_nodes[i];
    dummy_instance.rings[i].ndev=dummy_dev;dummy_instance.rings[i].fifoid=i;
    ipa.cmn_fifo_cfg[i].rx_fifo.depth=scenario==10?32:2048;
    ipa.cmn_fifo_cfg[i].tx_fifo.depth=32;
 }
 INIT_LIST_HEAD(&a.mem_list);INIT_LIST_HEAD(&other.mem_list);
 empty[1]=true;
 for(unsigned i=0;i<64;i++)device_owned[i]=true;
 if(scenario>=14){regression(&r);return 0;}
 if(scenario==9 || scenario==10) {lifecycle(&ep);return 0;}
 first_page.refs=1;
 struct sipa_recv_mem_list mem={.virt=storage,.dma_addr=0x100000,.page=&first_page,.size=32*2048};
 list_add_tail(&mem.list,&a.mem_list);
 if(scenario==11 || scenario==12) {interleave(&r,&a);return 0;}
 if(scenario==13) {
    a.need_fill_cnt=fail_after;
    assert(sipa_check_need_fill_cnt(&r)==(fail_after>=32));
    sipa_recv_wake_up();assert(r.fill_recv_waitq==(fail_after>=32));
    a.need_fill_cnt=0;
    assert(!sipa_fill_recv_thread(&r) && stop && !published);
    return 0;
 }
 int result=0;
 if(scenario>=6) {
    first_page.refs=2;a.depth=2048;
    a.need_fill_cnt=scenario==7?1056:64;
    if(scenario==8)r.suspended=true;
    if(scenario==6 && fault<WP)concurrent_rx=&a.need_fill_cnt;
    result=sipa_fill_free_fifo(&r,0,a.need_fill_cnt/32);
    assert(!r.active);
    if(scenario==8)assert(result==-EBUSY && !published && !errors && !warnings);
    else if(scenario==7)assert(!result && published==1056 && !a.need_fill_cnt && !errors && warnings==1);
    else if(fault==NONE)assert(!result && published==64 && a.need_fill_cnt==7 && !errors && !warnings);
    else if(fault==WP || fault==SHORT_SYNC) {
       assert(result==-EIO && !published && a.need_fill_cnt==64 && a.needs_reset && stopped[0]);
       assert(mappings==32 && !unmappings && !frees && !warnings);return 0;
    } else {
       assert(result==-ENOMEM && published==32 && a.need_fill_cnt==39 && errors==1 && !warnings);
       assert(sipa_check_need_fill_cnt(&r));
    }
    assert(allocations-frees==published && mappings-unmappings==published);
    return 0;
 }
 if(scenario>=4) {
    struct sk_buff *skb;dma_addr_t addr;bool heap=scenario==5;
    if(heap) {skb=__dev_alloc_skb(2048,0);addr=dma_map_single(&dev,skb->head,2048,DMA_FROM_DEVICE);}
    else {skb=sipa_build_rx_skb(&r,&mem,0);addr=mem.dma_addr;dma_sync_single_range_for_device(&dev,addr,0,2048,DMA_BIDIRECTIONAL);}
    assert(!sipa_put_recv_array_node(&a,skb,addr,heap));
    regbank[0].filled=1;tx_nodes[0][0]=(struct sipa_node_desc_tag){.address=addr+(fault==WRONG_ADDR),.length=fault==DESC?2048:64,.src=1,.dst=2,.net_id=3,.checksum=0xffff};
    int netid;u32 src,dst;
    struct sk_buff *received=sipa_recv_skb(&r,&netid,&src,&dst,fault==INVALID?32:0,0);
    if(fault>=NO_TX) {
       assert(!received && !a.rp && !hw_rp && !a.need_fill_cnt && a.needs_reset && stopped[0]);
       fault=NONE;tx_nodes[0][0].address=addr;
       assert(!sipa_recv_skb(&r,&netid,&src,&dst,0,0));
       assert(a.array[0].skb==skb && !a.rp && !hw_rp && !frees && !unmappings);
       assert(sipa_receiver_prepare_suspend(&r)==-EAGAIN && stopped[0]);
       return 0;
    }
    assert(unmappings==(heap?1:0) && (heap?!mapped[0]:!device_owned[0]));
    if(fault==NONE)assert(received==skb && !skb->freed && skb->len==64 && skb->ip_summed==CHECKSUM_UNNECESSARY && netid==3 && src==1 && dst==2);
    else assert(!received && skb->freed && frees==1 && a.need_fill_cnt==1 && hw_rp==1 && !a.needs_reset);
    return 0;
 }
 unsigned wanted=scenario==0?33:scenario==1?3:32;
 a.need_fill_cnt=wanted;
 if(scenario==3)a.depth=wanted;
 if(fault==FULL)a.wp=a.depth;
 unsigned before=a.wp;
 if(scenario==0)result=sipa_fill_free_node_by_alloc_skb(&r,0);
 else if(scenario==1)result=sipa_fill_remaining_node(&r,wanted,0);
 else if(scenario==2)result=sipa_fill_free_fifo_node(&r,0,1);
 else {
    u32 filled;
    r.suspended=true;
    result=sipa_prepare_free_node(&r,0,&filled);
    assert(filled==a.wp-before && !published && !wp_calls && a.need_fill_cnt==wanted);
    if(result) {
       assert(filled==(fault==FULL?0:fail_after) && first_page.refs==1+(int)filled);
       if(fault!=FULL)assert(sipa_init_free_fifo(&r,wanted,0)==-EIO && !published && a.need_fill_cnt==wanted);
       return 0;
    }
    result=sipa_init_free_fifo(&r,wanted,0);
 }
 if(fault==WP || fault==SHORT_SYNC) {
    assert(result==-EIO && !published && a.need_fill_cnt==wanted && a.needs_reset && stopped[0]);
    assert(!regbank[0].wp && !ipa.cmn_fifo_cfg[0].rx_fifo.wr && wp_calls==(fault==WP));
    assert(!frees && !unmappings && !sipa_check_need_fill_cnt(&r));
    assert(sipa_fill_free_fifo(&r,0,1)==-EBUSY && !sipa_rx_enter(&r,0));
    assert(sipa_receiver_prepare_suspend(&r)==-EAGAIN && stopped[0]);
    return 0;
 }
 unsigned expected=fault==NONE?wanted:fault==FULL?0:fail_after;
 assert(published==expected && a.wp-before==expected);
 assert(a.need_fill_cnt==(int)(wanted-expected));
 assert(allocations-frees==published);
 if(scenario==0)assert(mappings-unmappings==published);
 else assert(first_page.refs==1+(int)published);
 for(unsigned i=before;i<a.wp;i++) {
    struct sipa_skb_dma_addr_pair *e=&a.array[i&(a.depth-1)];
    assert(e->skb && !e->skb->freed && e->need_unmap==(scenario==0));
    if(scenario!=0) {
        unsigned slot=((char *)e->skb->head-(char *)storage)/2048;
        assert(e->dma_addr==0x100000+slot*2048 && device_owned[slot]);
        check_tail(&descriptors[i],e->skb);
    }
 }
 if(scenario==0 && fault!=NONE && fault!=FULL) {
    fault=NONE;sipa_fill_free_node_by_alloc_skb(&r,0);
    assert(published==wanted && !a.need_fill_cnt && a.wp==wanted);
    assert(allocations-frees==published && mappings-unmappings==published);
 }
 return 0;
}
