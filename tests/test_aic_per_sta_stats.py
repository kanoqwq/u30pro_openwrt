"""Host per-STA RX/TX accounting checks. No device access."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

DRIVER = (Path(__file__).resolve().parents[1] / "devices/u30pro/native/kernel/ums9632/"
          "overlay/drivers/unisoc_platform/aic8800/aic8800_fdrv")
CC = os.environ.get("CC") or shutil.which("clang") or shutil.which("cc")


def section(file, start, end):
    source = (DRIVER / file).read_text()
    i = source.index(start)
    return source[i:source.index(end, i + len(start))]


def fixture():
    # Include the actual push retry gate. Stop before queue credits and bus I/O.
    return (PREAMBLE
            + section("rwnx_defs.h", "struct rwnx_sta_stats {", "\n#if (defined CONFIG_HE")
            + section("hal_desc.h", "union rwnx_rate_ctrl_info {", "\n/* c.f")
            + section("lmac_msg.h", "struct mm_get_sta_info_cfm {", "\n};") + "\n};\n"
            + STUBS
            + section("rwnx_defs.h", "static inline void rwnx_sta_set_valid(", "extern u8 chip_id;")
            + section("rwnx_defs.h", "static inline bool is_multicast_sta(", "struct rwnx_sta *rwnx_get_sta")
            + section("rwnx_rx.c", "static void rwnx_sta_rx_account(", "u8 rwnx_rxdataind_aicwf(")
            + section("rwnx_tx.c", "static void rwnx_sta_tx_account(", "#ifdef CONFIG_RWNX_AMSDUS_TX")
            + "\n(void)user; (void)hw_queue; }\n"
            + FIRMWARE
            + section("rwnx_main.c", "static struct rwnx_sta *rwnx_station_lookup(",
                      "/**\n * @add_mpath:")
            + CASES)


PREAMBLE = r"""
#include <assert.h>
#include <errno.h>
#include <linux/nl80211.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef uint32_t u32, u32_l;
typedef uint64_t u64;
#define ETH_ALEN 6
#define ETH_HLEN 14
#define ALIGN(n,a) (((n)+(a)-1)&~((a)-1))
#define ieee80211_has_morefrags(fc) ((fc)&0x400)
#define BIT(n) (1ULL << (n))
#define KERNEL_VERSION(x,y,z) (((x)<<16)+((y)<<8)+(z))
#define LINUX_VERSION_CODE KERNEL_VERSION(6,12,94)
struct rx_vector_1 {
    int ch_bw, format_mod, leg_rate;
    struct { int short_gi, mcs, num_extn_ss, nss, ru_size, gi_type, dcm; } ht,vht,he;
};
struct hw_vect { struct rx_vector_1 rx_vect1; };
struct rwnx_rx_rate_stats { int *table; };
"""

STUBS = r"""
#define NX_REMOTE_STA_MAX 32
#define NX_REMOTE_STA_MAX_FOR_OLD_IC 10
enum { PRODUCT_ID_AIC8801, PRODUCT_ID_AIC8800DC, PRODUCT_ID_AIC8800DW, PRODUCT_ID_AIC8800D80X2 };
static struct sdio { int chipid; } chip = { PRODUCT_ID_AIC8800D80X2 };
static struct platform { struct sdio *sdiodev; } platform = { &chip }, *g_rwnx_plat = &platform;
static u8 chip_id;
struct rwnx_sta {
    struct rwnx_sta *next;
    u8 sta_idx, vif_idx, mac_addr[6];
    bool valid;
    struct rwnx_sta_stats stats;
};
struct rwnx_hw {
    pthread_mutex_t cb_lock, tx_lock;
    struct rwnx_sta sta_table[NX_REMOTE_STA_MAX+4];
    struct { unsigned long last_tx; } stats;
};
static struct rwnx_hw hw = { .cb_lock=PTHREAD_MUTEX_INITIALIZER, .tx_lock=PTHREAD_MUTEX_INITIALIZER };
static _Thread_local unsigned held;
static unsigned lock_bit(pthread_mutex_t *p) { return p == &hw.cb_lock ? 1 : 2; }
static void spin_lock_bh(pthread_mutex_t *p) {
    unsigned bit = lock_bit(p);
    assert(!(held & bit) && !(bit == 1 && held == 2));
    assert(!pthread_mutex_lock(p)); held |= bit;
}
static void spin_unlock_bh(pthread_mutex_t *p) {
    unsigned bit = lock_bit(p);
    assert(held & bit); held &= ~bit; assert(!pthread_mutex_unlock(p));
}
#define lockdep_assert_held(p) assert(held & lock_bit(p))
#define list_for_each_entry(it,head,member) for ((it)=*(head); (it); (it)=(it)->next)
#define ether_addr_equal(a,b) (!memcmp((a),(b),ETH_ALEN))
#define RWNX_VIF_TYPE(v) ((v)->type)
struct rwnx_vif {
    struct rwnx_hw *rwnx_hw;
    int type;
    union { struct {struct rwnx_sta *ap;} sta; struct {struct rwnx_sta *sta_list;} ap; };
    struct {u64 rx_bytes,tx_bytes,rx_packets,tx_packets;} net_stats;
};
static struct rwnx_vif vif = { .rwnx_hw=&hw, .type=NL80211_IFTYPE_AP, .net_stats={11,22,33,44} };
struct net_device { struct rwnx_vif *priv; };
static struct net_device dev = { &vif };
struct wiphy;
#define netdev_priv(d) ((d)->priv)
struct hw_rxhdr { u8 flags_sta_idx, flags_vif_idx, flags_is_80211_mpdu, flags_is_amsdu; };
struct ieee80211_hdr { u16 frame_control, duration; u8 addr1[6],addr2[6],addr3[6]; u16 seq; };
#define ieee80211_is_data_present(fc) (((fc)&0x4c)==0x08)
struct sk_buff { u8 *data; unsigned len; };
struct hostdesc { u8 staid, vif_idx, eth_dest_addr[6]; u16 flags; };
struct rwnx_hwq { u16 id; };
struct rwnx_txq { struct rwnx_hwq *hwq; int nb_retry, pkt_sent; struct sk_buff *last_retry_skb; };
struct rwnx_sw_txhdr {
    struct rwnx_sta *rwnx_sta; struct rwnx_vif *rwnx_vif; struct rwnx_txq *txq;
    struct sk_buff *skb; struct { struct hostdesc host; } desc;
    u16 frame_len; u8 raw_frame;
};
struct rwnx_txhdr { struct rwnx_sw_txhdr *sw_hdr; };
#define TXU_CNTRL_MGMT BIT(3)
#define TXU_CNTRL_USE_4ADDR BIT(8)
#define RWNX_PUSH_RETRY BIT(0)
#define WARN(b,...) assert(!(b))
#define AICWFDBG(...) ((void)0)
#define jiffies 200
#define jiffies_to_msecs(j) (j)
enum {FORMATMOD_NON_HT,FORMATMOD_NON_HT_DUP_OFDM,FORMATMOD_HT_MF,FORMATMOD_HT_GF,
      FORMATMOD_VHT,FORMATMOD_HE_SU,FORMATMOD_HE_MU,FORMATMOD_HE_ER};
enum {PHY_CHNL_BW_20,PHY_CHNL_BW_40,PHY_CHNL_BW_80,PHY_CHNL_BW_160};
enum {RATE_INFO_BW_20,RATE_INFO_BW_40,RATE_INFO_BW_80,RATE_INFO_BW_160,RATE_INFO_BW_HE_RU};
enum {RATE_INFO_FLAGS_MCS=1,RATE_INFO_FLAGS_SHORT_GI=2,RATE_INFO_FLAGS_VHT_MCS=4,RATE_INFO_FLAGS_HE_MCS=8};
static u16 tx_legrates_lut_rate[] = { 10 };
static struct { int rate; } legrates_lut[] = {{10}};
struct station_info {
    u64 filled, rx_bytes, tx_bytes;
    u32 rx_packets, tx_packets, tx_failed, inactive_time;
    int signal;
    struct { int flags,legacy,nss,mcs,bw,he_ru_alloc,he_gi,he_dcm; } rxrate,txrate;
};
"""

FIRMWARE = r"""
static int fw_error;
static bool recycle;
static void set_valid(struct rwnx_sta *s, bool valid) {
    spin_lock_bh(&hw.cb_lock);
    rwnx_sta_set_valid(&hw, s, valid);
    spin_unlock_bh(&hw.cb_lock);
}
static int rwnx_send_get_sta_info_req(struct rwnx_hw *h, u8 idx, struct mm_get_sta_info_cfm *cfm) {
    assert(!held && h == &hw && idx < NX_REMOTE_STA_MAX);
    if (fw_error) return fw_error;
    if (recycle) {
        set_valid(&h->sta_table[idx], false);
        set_valid(&h->sta_table[idx], true);
    }
    cfm->rate_info = 0;
    cfm->txfailed = idx + 7;
    cfm->rssi = (u8)(-30-idx);
    return 0;
}
"""

CASES = r"""
#define A (&hw.sta_table[0])
#define B (&hw.sta_table[1])
static const u8 group[] = {1,0,94,0,0,1}, bc[] = {255,255,255,255,255,255};
static void rx(u8 idx, u8 vi, const u8 *ta, const u8 *ra, u16 fc, unsigned len) {
    struct ieee80211_hdr mac = {.frame_control=fc};
    memcpy(mac.addr1,ra,6); memcpy(mac.addr2,ta,6);
    struct sk_buff skb = {(u8 *)&mac,len};
    struct hw_rxhdr hdr = {idx,vi,0};
    rwnx_sta_rx_account(&hw,&hdr,&skb,24);
}
static void tx(struct rwnx_sta *sta, const u8 *da, u16 len, u16 flags, int retry) {
    struct sk_buff skb = {0};
    struct rwnx_hwq q = {0};
    struct rwnx_txq txq = {.hwq=&q,.nb_retry=(retry==2),.last_retry_skb=&skb};
    struct rwnx_sw_txhdr sw = {.rwnx_sta=sta,.rwnx_vif=&vif,.txq=&txq,.skb=&skb,.frame_len=len};
    sw.desc.host.staid=sta?sta->sta_idx:255;
    sw.desc.host.vif_idx=2; sw.desc.host.flags=flags;
    memcpy(sw.desc.host.eth_dest_addr,da,6);
    struct rwnx_txhdr hdr={&sw};
    spin_lock_bh(&hw.tx_lock);
    rwnx_tx_push(&hw,&hdr,retry==1 ? RWNX_PUSH_RETRY : 0);
    spin_unlock_bh(&hw.tx_lock);
}
static struct station_info check(struct rwnx_sta *s, int idx, u64 rb,u32 rp,u64 tb,u32 tp) {
    struct station_info d={0},g={0}; u8 mac[6];
    assert(!rwnx_cfg80211_dump_station(NULL,&dev,idx,mac,&d));
    assert(ether_addr_equal(mac,s->mac_addr));
    assert(!rwnx_cfg80211_get_station(NULL,&dev,mac,&g));
    u64 mask=BIT(NL80211_STA_INFO_RX_BYTES64)|BIT(NL80211_STA_INFO_TX_BYTES64)|
        BIT(NL80211_STA_INFO_RX_PACKETS)|BIT(NL80211_STA_INFO_TX_PACKETS)|BIT(NL80211_STA_INFO_TX_FAILED);
    assert((d.filled & mask)==mask && (g.filled & mask)==mask);
    assert(d.rx_bytes==rb && d.rx_packets==rp && d.tx_bytes==tb && d.tx_packets==tp);
    assert(g.rx_bytes==rb && g.rx_packets==rp && g.tx_bytes==tb && g.tx_packets==tp);
    assert(d.tx_failed==7U+s->sta_idx && g.tx_failed==d.tx_failed);
    assert(d.signal==-30-s->sta_idx && g.signal==d.signal);
    return d;
}
static void two_peers(void) {
    rx(0,2,A->mac_addr,B->mac_addr,0x108,110);
    rx(1,2,B->mac_addr,A->mac_addr,0x188,212);
    rx(1,2,B->mac_addr,A->mac_addr,0x108,300);
    tx(A,A->mac_addr,400,0,0); tx(A,A->mac_addr,13,0,0); tx(B,B->mac_addr,62,0,0);
    tx(A,A->mac_addr,400,0,1); tx(A,A->mac_addr,400,0,2); tx(B,B->mac_addr,70,TXU_CNTRL_MGMT,0);
    check(A,0,110,1,413,2); check(B,1,512,2,62,1);
}
static void aggregate(void) {
    struct { struct ieee80211_hdr mac; u8 qos[2], data[50]; } frame={.mac.frame_control=0x188};
    memcpy(frame.mac.addr2,A->mac_addr,6);
    frame.data[13]=9;                 /* 23 bytes, one byte padding */
    frame.data[24+13]=12;             /* 26 bytes */
    struct sk_buff skb={(u8 *)&frame,sizeof(frame)};
    struct hw_rxhdr hdr={0,2,0,1};
    rwnx_sta_rx_account(&hw,&hdr,&skb,26);
    check(A,0,76,2,0,0);
    frame.data[24+13]=255;            /* truncated second subframe */
    rwnx_sta_rx_account(&hw,&hdr,&skb,26);
    check(A,0,152,3,0,0);
    rx(0,2,A->mac_addr,bc,0x508,80); rx(0,2,A->mac_addr,bc,0x108,50);
    check(A,0,282,4,0,0);
}
static void groups(void) {
    struct rwnx_sta *m=&hw.sta_table[NX_REMOTE_STA_MAX];
    m->valid=true; m->sta_idx=NX_REMOTE_STA_MAX; m->vif_idx=2;
    tx(m,bc,90,0,0); tx(m,group,80,0,0);
    assert(!m->stats.tx_packets);
    rx(0,2,A->mac_addr,bc,0x108,92); rx(0,2,A->mac_addr,group,0x108,106);
    check(A,0,198,2,0,0); check(B,1,0,0,0,0);
    vif.type=NL80211_IFTYPE_STATION; vif.sta.ap=B;
    rx(1,2,B->mac_addr,bc,0x208,201); tx(B,group,78,0,0);
    check(B,0,201,1,78,1);
    u8 mac[6]; struct station_info d={0};
    assert(rwnx_cfg80211_dump_station(NULL,&dev,1,mac,&d)==-ENOENT);
    assert(rwnx_cfg80211_get_station(NULL,&dev,A->mac_addr,&d)==-ENOENT);
    vif.sta.ap=NULL;
    assert(rwnx_cfg80211_dump_station(NULL,&dev,0,mac,&d)==-ENOENT);
}
static void unknown(void) {
    u8 mac[6]; struct station_info d={0};
    rx(255,2,A->mac_addr,bc,8,50); rx(240,2,A->mac_addr,bc,8,50);
    rx(0,3,A->mac_addr,bc,8,50); rx(0,2,B->mac_addr,bc,8,50);
    rx(0,2,A->mac_addr,bc,0x48,50); rx(0,2,A->mac_addr,bc,8,12);
    tx(NULL,bc,90,0,0); tx(A,B->mac_addr,80,0,0);
    assert(rwnx_cfg80211_get_station(NULL,&dev,group,&d)==-ENOENT);
    assert(rwnx_cfg80211_dump_station(NULL,&dev,2,mac,&d)==-ENOENT);
    check(A,0,0,0,0,0); check(B,1,0,0,0,0);
    fw_error=-EIO;
    assert(rwnx_cfg80211_dump_station(NULL,&dev,0,mac,&d)==-EIO);
    assert(rwnx_cfg80211_get_station(NULL,&dev,A->mac_addr,&d)==-EIO);
}
static void reassoc(void) {
    struct station_info d={0}; u8 mac[6];
    tx(A,A->mac_addr,50,0,0); rx(0,2,A->mac_addr,bc,8,95);
    set_valid(A,false);
    tx(A,A->mac_addr,70,0,0); rx(0,2,A->mac_addr,bc,8,70);
    assert(!A->stats.rx_packets && !A->stats.tx_packets && !A->stats.rx_bytes && !A->stats.tx_bytes);
    assert(rwnx_cfg80211_get_station(NULL,&dev,A->mac_addr,&d)==-ENOENT);
    check(B,0,0,0,0,0);
    A->mac_addr[5]=7; set_valid(A,true); check(A,0,0,0,0,0);
    tx(A,A->mac_addr,48,0,0); recycle=true;
    assert(rwnx_cfg80211_dump_station(NULL,&dev,0,mac,&d)==-ENOENT);
    recycle=false; check(A,0,0,0,0,0);
}
static void overflow(void) {
    A->stats.rx_bytes=A->stats.tx_bytes=A->stats.rx_packets=A->stats.tx_packets=UINT32_MAX;
    rx(0,2,A->mac_addr,bc,8,100); tx(A,A->mac_addr,40,0,0);
    check(A,0,UINT32_MAX+100ULL,0,UINT32_MAX+40ULL,0);
    assert(A->stats.tx_packets==1ULL<<32 && A->stats.rx_packets==1ULL<<32);
    A->stats.rx_bytes=A->stats.tx_bytes=UINT64_MAX-1;
    rx(0,2,A->mac_addr,bc,8,80); tx(A,A->mac_addr,40,0,0);
    check(A,0,78,1,38,1);
}
enum { N=20000 };
static pthread_barrier_t barrier;
static void *worker(void *arg) {
    pthread_barrier_wait(&barrier);
    for (int i=0;i<N;i++) {
        if (arg) tx(A,A->mac_addr,91,0,0);
        else rx(0,2,A->mac_addr,bc,8,73);
    }
    return NULL;
}
static void concurrent(void) {
    pthread_t t[4]; u8 mac[6];
    assert(!pthread_barrier_init(&barrier,NULL,5));
    for(int i=0;i<4;i++) assert(!pthread_create(&t[i],NULL,worker,i%2?A:NULL));
    pthread_barrier_wait(&barrier);
    for(int i=0;i<N;i++) {
        struct station_info d={0};
        assert(!rwnx_cfg80211_dump_station(NULL,&dev,0,mac,&d));
        assert(d.rx_bytes==73ULL*d.rx_packets && d.tx_bytes==91ULL*d.tx_packets);
    }
    for(int i=0;i<4;i++) assert(!pthread_join(t[i],NULL));
    assert(!pthread_barrier_destroy(&barrier));
    check(A,0,2*N*73,2*N,2*N*91,2*N);
}
int main(int argc,char **argv) {
    assert(argc==2);
    vif.ap.sta_list=A; A->next=B;
    for (u8 i=0;i<2;i++) {
        struct rwnx_sta *s=&hw.sta_table[i];
        s->sta_idx=i; s->vif_idx=2; s->mac_addr[0]=2; s->mac_addr[5]=i+1; set_valid(s,true);
    }
    if (!strcmp(argv[1],"two")) two_peers();
    else if (!strcmp(argv[1],"groups")) groups();
    else if (!strcmp(argv[1],"aggregate")) aggregate();
    else if (!strcmp(argv[1],"unknown")) unknown();
    else if (!strcmp(argv[1],"reassoc")) reassoc();
    else if (!strcmp(argv[1],"overflow")) overflow();
    else if (!strcmp(argv[1],"concurrent")) concurrent();
    else assert(0);
    assert(!held && vif.net_stats.rx_bytes==11 && vif.net_stats.tx_bytes==22 &&
           vif.net_stats.rx_packets==33 && vif.net_stats.tx_packets==44);
    return 0;
}
"""


@unittest.skipUnless(sys.platform == "linux" and CC, "requires Linux headers and host C compiler")
class PerStaStats(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory(prefix="f50-track-a-test-")
        cls.addClassCleanup(temp.cleanup)
        src = Path(temp.name) / "stats.c"
        cls.exe = src.with_suffix("")
        src.write_text(fixture())
        subprocess.run([CC, "-std=gnu11", "-O1", "-g", "-pthread", "-Wall", "-Werror",
                        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        str(src), "-o", str(cls.exe)], check=True)

    def scenario(self, name):
        subprocess.run([str(self.exe), name], check=True, timeout=15)

    def test_two_peers_and_retries(self): self.scenario("two")
    def test_amsdu_padding_truncation_and_fragments(self): self.scenario("aggregate")
    def test_bcmc_and_client_mode(self): self.scenario("groups")
    def test_unknown_mismatch_and_fw_error(self): self.scenario("unknown")
    def test_free_and_reassoc_during_dump(self): self.scenario("reassoc")
    def test_counter_and_uapi_wrap(self): self.scenario("overflow")
    def test_concurrent_readers_and_writers(self): self.scenario("concurrent")

    def test_wiring(self):
        rx, tx, main, msg = [(DRIVER / ("rwnx_" + n + ".c")).read_text()
                             for n in ("rx", "tx", "main", "msg_rx")]
        self.assertEqual(rx.count("rwnx_sta_rx_account("), 2)
        self.assertLess(rx.index("rwnx_sta_rx_account(rwnx_hw"), rx.index("skb_pull(skb, pull_len-8);", rx.index("u8 rwnx_rxdataind_aicwf(")))
        self.assertEqual(tx.count("rwnx_sta_tx_account("), 2)
        self.assertEqual(main.count("rwnx_sta_set_valid("), 5)
        self.assertEqual(msg.count("rwnx_sta_set_valid("), 5)
        self.assertIn(".dump_station = rwnx_cfg80211_dump_station,", main)


if __name__ == "__main__":
    unittest.main()
