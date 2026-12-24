"""Actual receive producers: publication ownership, partial failure and retry."""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

TOP=Path(__file__).resolve().parents[1]
BASE=Path(os.environ.get('SIPA_TEST_SOURCE',TOP/'devices/u30pro/native/kernel/ums9632/overlay/drivers/unisoc_platform/net/sipa_v3'))


def function(text,name):
    m=re.search(r'(?m)^(?=\w)(?:static )?[\w *]+\b'+name+r'\([^;]*?\)\s*\{',text)
    if not m: raise AssertionError(name)
    end,depth=m.end(),1
    while depth:
        depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[m.start():end]


@unittest.skipUnless(os.name=='posix','POSIX C fixture')
class ReceiveBuffers(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp=tempfile.TemporaryDirectory(prefix='sipa-buffers-')
        cls.addClassCleanup(cls.temp.cleanup)
        src=Path(cls.temp.name)/'receive.c';cls.exe=src.with_suffix('')
        text=(BASE/'sipa_skb_recv.c').read_text()
        hal=(BASE/'sipa_hal.c').read_text()
        phy=(BASE/'sipa_phy_r3p0/sipa_cmn_fifo_phy.c').read_text()
        dummy=(BASE/'sipa_dummy.c').read_text()
        core=(BASE/'sipa_core.c').read_text()
        priv=(BASE/'sipa_priv.h').read_text()
        nic=(BASE/'sipa_nic.c').read_text()
        debug=(BASE/'sipa_debugfs.c').read_text()
        types=priv[priv.index('enum sipa_rx_fault_reason {'):priv.index('struct sipa_recv_mem_list {')]
        bodies='\n'.join((
            *(function(phy, name) for name in (
                'ipa_phy_get_tx_fifo_filled_depth', 'ipa_phy_update_tx_fifo_rptr',
                'ipa_phy_update_tx_fifo_wptr', 'ipa_cmn_fifo_phy_add_tx_fifo_rptr',
                'ipa_cmn_fifo_phy_get_rx_node_wptr', 'ipa_cmn_fifo_phy_get_tx_node_rptr',
                'ipa_sync_pkt_from_tx_fifo', 'ipa_sync_pkt_to_rx_fifo')),
            function(phy,'ipa_phy_update_rx_fifo_wptr'),
            function(phy,'ipa_cmn_fifo_phy_add_rx_fifo_wptr'),
            function(hal,'sipa_hal_add_rx_fifo_wptr'),
            function(hal,'sipa_hal_get_tx_node_rptr'),
            text[text.index('#define SIPA_MAX_ORDER'):],
            function(hal,'sipa_hal_resume_cmn_fifo'),
            function(nic,'sipa_nic_rx'),
            function(dummy,'sipa_dummy_schedule_rx'),
            function(dummy,'sipa_dummy_recv_trigger'),
            function(dummy,'sipa_dummy_recv_rekick'),
            function(dummy,'sipa_dummy_rx_clean'),
            function(dummy,'sipa_dummy_rx_poll'),
            function(debug,'need_fill_cnt_show'),
            function(core,'sipa_warn_faulted_resume'),
            function(core,'sipa_prepare_resume'),
            function(core,'sipa_resume_for_pam'),
            function(core,'sipa_resume_work'),
            function(core,'sipa_ap_suspend'),
            function(core,'sipa_thread_prepare_suspend')))
        src.write_text((TOP/'tests/fixtures/sipa_receive_buffers.c').read_text()
                       .replace('/* RX_TYPES */',types).replace('/* PRODUCTION_FUNCTIONS */',bodies))
        result=subprocess.run(['clang','-std=gnu11','-O1','-g','-pthread','-Wall','-Werror','-fsanitize=address,undefined',
                               '-fno-sanitize-recover=all',str(src),'-o',str(cls.exe)],capture_output=True,text=True)
        if result.returncode: raise AssertionError(result.stderr)

    def scenario(self,producer,fault,after=0):
        result=subprocess.run([str(self.exe),str(producer),str(fault),str(after)],capture_output=True,text=True,timeout=5)
        self.assertEqual(result.returncode,0,result.stdout+result.stderr)

    def test_page_mapping_failure_and_device_teardown(self):
        text=(BASE/'sipa_skb_recv.c').read_text()
        body=function(text,'sipa_alloc_mem')
        template=(TOP/'tests/fixtures/sipa_alloc_mem.c').read_text()
        with tempfile.TemporaryDirectory(prefix='sipa-devres-') as directory:
            source=Path(directory)/'alloc.c'; binary=source.with_suffix('')
            for broken in (False,True):
                code=body.replace('devm_kfree(receiver->dev, mem)', 'kfree(mem)') if broken else body
                source.write_text(template.replace('/* PRODUCTION_FUNCTION */',code))
                build=subprocess.run(['cc','-std=gnu11','-Wall','-Werror',
                    '-fsanitize=address,undefined','-fno-pie','-no-pie',str(source),'-o',str(binary)],capture_output=True,text=True)
                self.assertEqual(build.returncode,0,build.stderr)
                result=subprocess.run([str(binary)],capture_output=True,text=True,timeout=5)
                if broken:
                    self.assertNotEqual(result.returncode,0,'Old devres release mismatch was not detected')
                    self.assertIn('record_live',result.stderr)
                else: self.assertEqual(result.returncode,0,result.stdout+result.stderr)

    def test_success_and_batch_boundary(self):
        for producer in range(4):
            with self.subTest(producer=producer):self.scenario(producer,0)

    def test_snapshot_concurrent_rx_and_fallback_outcomes(self):
        for fault in (0,1,2,3):
            with self.subTest(fault=fault):self.scenario(6,fault,32)
        self.scenario(7,0)
        self.scenario(8,0)

    def test_heap_allocation_and_mapping_failures_are_retryable(self):
        for fault in (1,2):
            for after in (0,2):
                with self.subTest(fault=fault,after=after):self.scenario(0,fault,after)

    def test_descriptor_failure_before_and_after_batch_publication(self):
        for producer,after in ((0,0),(0,32),(1,0),(1,2),(2,0),(2,2)):
            with self.subTest(producer=producer,after=after):self.scenario(producer,3,after)

    def test_page_skb_failure_keeps_reference_and_partial_count_balanced(self):
        for producer in (1,2):
            for after in (0,2):
                with self.subTest(producer=producer,after=after):self.scenario(producer,4,after)

    def test_full_ownership_ring_does_not_publish_untracked_buffers(self):
        for producer in range(4):
            with self.subTest(producer=producer):self.scenario(producer,5)

    def test_initial_build_failure_keeps_dma_address_with_actual_buffer(self):
        for after in (0,2):
            with self.subTest(after=after):self.scenario(3,4,after)

    def test_initial_descriptor_failure_does_not_publish_prefix(self):
        for after in (0,2):
            with self.subTest(after=after):self.scenario(3,3,after)

    def test_receive_error_reclaims_cpu_ownership_before_validation(self):
        for producer in (4,5):
            for fault in (0,3):
                with self.subTest(producer=producer,fault=fault):self.scenario(producer,fault)
    def test_init_unwinds_arrays_pages_maps_slots_and_kthread(self):
        for fault,after in ((1,0),(1,2),(1,4),(1,6),(2,1),(3,34),(4,34),(9,1),(10,0)):
            with self.subTest(fault=fault,after=after):
                self.scenario(9,fault,after)

    def test_reopen_is_per_queue_and_rejects_partial_ring(self):
        for fault in (0,4,6,7):
            with self.subTest(fault=fault):self.scenario(10,fault)

    def test_short_sync_and_wp_eio_pin_debt_until_reset(self):
        for producer in (0,1,2,3,6):
            for fault in (6,7):
                with self.subTest(producer=producer,fault=fault):self.scenario(producer,fault)

    def test_dma_tail_sentinel_initial_batch_and_suspend_tail(self):
        for producer in (1,2,3):
            with self.subTest(producer=producer):self.scenario(producer,0)

    def test_null_invalid_descriptor_does_not_consume_or_repair_by_retry(self):
        for fault in (8,11,12):
            with self.subTest(fault=fault):self.scenario(4,fault)

    def test_suspend_waits_across_poll_rp_debt_gap(self):
        self.scenario(11,0)

    def test_suspend_waits_for_refill_and_rechecks_all_queues(self):
        self.scenario(12,0)
        self.scenario(12,6)

    def test_refill_wake_boundary_and_stop_without_debt(self):
        for count in (31,32,64,65):
            with self.subTest(count=count):self.scenario(13,0,count)

    def test_poll_crosses_descriptor_wrap(self):
        self.scenario(14,0,0)

    def test_refill_crosses_phase_wrap(self):
        self.scenario(15,0,0)

    def test_reopen_nonzero_rp_then_consume_all(self):
        self.scenario(16,0,0)

    def test_reopen_u32_cursor_wrap(self):
        self.scenario(17,0,0)

    def test_suspend_pending_tx_preflight(self):
        self.scenario(18,0,0)
        self.scenario(18,0,1)

    def test_suspend_rollback_stopped_subset(self):
        self.scenario(19,0,0)
        self.scenario(19,0,1)
        self.scenario(19,0,2)

    def test_completion_arrives_after_preflight(self):
        self.scenario(20,0,0)
        self.scenario(20,0,1)

    def test_zero_src_retry_boundary(self):
        self.scenario(21,0,9)
        self.scenario(21,0,10)

    def test_wrong_dma_after_valid_prefix(self):
        self.scenario(22,0,0)

    def test_other_map_dma_never_freed(self):
        self.scenario(23,0,0)

    def test_invalid_length_after_valid_prefix(self):
        self.scenario(24,0,0)

    def test_tx_rp_readback_failure(self):
        self.scenario(25,0,0)
        self.scenario(25,0,1)

    def test_faulted_stage_zero_and_ep_resume(self):
        self.scenario(26,0,0)

    def test_retained_fifo_never_republished(self):
        self.scenario(27,0,0)

    def test_verified_reset_recovers_only_faulted_queue(self):
        self.scenario(28,0,0)

    def test_incomplete_ring_never_rebuilt(self):
        self.scenario(29,0,0)

    def test_trial1_complementary_fifo_counts(self):
        self.scenario(30,0,0)
        self.scenario(30,0,1)


if __name__=='__main__':unittest.main(verbosity=2)
