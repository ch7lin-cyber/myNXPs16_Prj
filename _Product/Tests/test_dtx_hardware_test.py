"""Offline verification of the DTX hardware runner; no serial port is opened."""
import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'Tools'))
import dtx_hardware_test as dtx


class Tests(unittest.TestCase):
    def bench(self, **options):
        args = dtx.parser().parse_args(['--port', 'fake'])
        args.channels = options.pop('channels', [0, 1, 2, 3])
        for key, value in options.items():
            setattr(args, key, value)
        return dtx.Bench(Mock(), args)

    def test_defaults_and_endpoint_calculation(self):
        bench = self.bench()
        self.assertEqual(bench.args.baud, 921600)
        self.assertTrue(bench.args.all_sensors)
        self.assertEqual(len(dtx.SENSOR_CODES), 24)
        for mv, expected in ((0, 0), (250, 16384), (500, 32768), (750, 49151), (1000, 65535)):
            self.assertEqual(dtx.dac_code(mv, 0, 65535), expected)
        self.assertEqual(dtx.dac_code(500, 1000, 11000), 6000)
        for pv, expected in ((25.35, 254), (-25.35, -254), (99999, 32767), (-99999, -32768)):
            self.assertEqual(dtx.pv_word(pv), expected)
        self.assertEqual(dtx.signed16(0x8000), -32768)

    def test_exception_is_not_confused_with_timeout(self):
        bench = self.bench()
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertTrue(bench.case('reject', lambda: bench.expected_exception(
                Mock(side_effect=dtx.ModbusError('Modbus exception: function=0x86, code=0x03')), 3)))
            self.assertFalse(bench.case('timeout', lambda: bench.expected_exception(
                Mock(side_effect=dtx.ModbusError('response timeout')), 3)))
            self.assertFalse(bench.case('accepted', lambda: bench.expected_exception(Mock(), 3)))
        self.assertEqual([r['status'] for r in bench.results], ['PASS', 'FAIL', 'FAIL'])

    def test_busy_retry_only_for_explicit_04(self):
        bench = self.bench()
        action = Mock(side_effect=[dtx.ModbusError('Modbus exception: function=0x86, code=0x04'), None])
        with patch.object(dtx.time, 'sleep'):
            bench.command_when_ready(action)
        self.assertEqual(action.call_count, 2)
        timeout = Mock(side_effect=dtx.ModbusError('response timeout'))
        with self.assertRaises(dtx.ModbusError):
            bench.command_when_ready(timeout)
        self.assertEqual(timeout.call_count, 1)

    def test_fc04_decode_and_bad_byte_count(self):
        client = object.__new__(dtx.DtxClient)
        client._exchange = Mock(return_value=bytes.fromhex('0204041234FFFF'))
        self.assertEqual(client.read_input_registers(0x490D, 2), [0x1234, 0xFFFF])
        client._exchange.assert_called_once_with(struct.pack('>BHH', 4, 0x490D, 2), 4)
        client._exchange.return_value = bytes.fromhex('0204021234')
        with self.assertRaises(AssertionError):
            client.read_input_registers(0x490D, 2)

    def test_restore_continues_after_output_failure(self):
        bench = self.bench(channels=[0])
        bench.saved = dict(temperature=[[0, 0, 61, 0x3F00, 0, 0, 0, 48, 1, 0, 0]],
                           pwm=[1000, 111, 1] * 4 + [0, 0, 0],
                           dac=[123, 456, 789, 999, 0, 0, 0, 0, 0], do=[5, 0, 0, 0, 0, 0],
                           reserved={address: 0 for address in dtx.RESERVED})
        bench.mutated = True
        writes = []
        def multi(address, values):
            writes.append((address, list(values)))
            if address == 0x4910:
                raise dtx.ModbusError('response timeout')
        bench.multi = multi
        bench.write = Mock(return_value=None)
        bench.wait_equal = Mock(return_value=None)
        bench.apply_temperature = Mock()
        with contextlib.redirect_stdout(io.StringIO()):
            bench.restore()
        self.assertEqual([item[0] for item in writes[:4]], [0x4910, 0x1300, 0x1400, 0x1510])
        self.assertEqual(writes[2][1], [123, 456, 789, 999, 0xA5A5])
        self.assertEqual(bench.results[0]['status'], 'ERROR')
        self.assertEqual(bench.results[3]['status'], 'PASS')
        bench.apply_temperature.assert_called_once_with(0)
        self.assertTrue(any(row['name'] == 'restore.CH0.temperature' for row in bench.results))

    def test_keyboard_interrupt_reaches_restore(self):
        bench = self.bench(channels=[0])
        def case(name, action):
            if name == 'reserved.FC03_04_06_10':
                raise KeyboardInterrupt()
            return True
        bench.case = case
        bench.restore = Mock()
        with self.assertRaises(KeyboardInterrupt):
            bench.run()
        bench.restore.assert_called_once()

    def test_read_only_does_not_run_mutations(self):
        bench = self.bench(channels=[0], read_only=True)
        bench.identity = Mock(return_value={})
        bench.snapshot = Mock(return_value={})
        bench.inventory = Mock(return_value={})
        bench.adc = Mock(return_value={})
        bench.health = Mock(return_value={})
        bench.digital_inputs = Mock(return_value={})
        bench.capture_health = Mock(return_value={})
        bench.write = Mock(side_effect=AssertionError('unexpected write'))
        bench.multi = Mock(side_effect=AssertionError('unexpected FC10'))
        with contextlib.redirect_stdout(io.StringIO()):
            bench.run()
        bench.write.assert_not_called()
        bench.multi.assert_not_called()

    def test_connection_failure_still_creates_reports(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(dtx, 'connect', side_effect=RuntimeError('No DUT')):
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                code = dtx.main(['--port', 'fake', '--output-dir', folder])
            self.assertEqual(code, 2)
            report_path = next(Path(folder).rglob('report.json'))
            report = json.loads(report_path.read_text())
            self.assertIn('No DUT', report['fatal_error'])
            self.assertTrue(report_path.with_name('results.csv').is_file())
            self.assertTrue(report_path.with_name('transactions.jsonl').is_file())

    def test_ambiguous_station_scan_closes_probes(self):
        args = self.bench().args
        probes = [Mock(), Mock()]
        with patch.object(dtx, 'DtxClient', side_effect=probes):
            with self.assertRaisesRegex(RuntimeError, 'found \\[1, 2\\]'):
                dtx.connect(args, io.StringIO())
        for client in probes:
            client.close.assert_called_once()

    def test_identity_never_reads_write_only_apply_key(self):
        bench = self.bench()
        bench.client.slave_id = 1
        version = [1, 0, 0, 1, 1, 1, 1, 1, 1]
        requests = []
        def read(address, count=1):
            requests.append((address, count))
            if address <= 0x1208 < address + count:
                raise dtx.ModbusError('Modbus exception: function=0x83, code=0x02')
            return {(0x2000, 9): version, (0x1540, 4): [1, 2, 1, 0],
                    (0x1200, 8): [7, 8, 0, 1, 1, 1, 1, 1000],
                    (0x1209, 3): [0, 0, 0]}[(address, count)]
        bench.read = read
        bench.client.read_input_registers.return_value = version
        result = bench.identity()
        self.assertEqual(result['serial'][6], 1)
        self.assertIsNone(result['serial'][8])
        self.assertIn((0x1200, 8), requests)
        self.assertIn((0x1209, 3), requests)

    def test_restore_temperature_uses_supported_firmware_requests(self):
        bench = self.bench(channels=[0])
        original = [0, 0, 140, 0x3F00, 0, 0, 0, 113, 1, 0, 0]
        bench.saved = {'temperature': [original]}
        active = {0x1003: 0x4000, 0x1004: 0, 0x1007: 48, 0x1008: 0, 0x100A: 10}
        pending = dict(active)
        writes = []
        def multi(address, values):
            # These are the actual supported firmware FC10 cases used here.
            if address != 0x1003 or len(values) != 2:
                raise dtx.ModbusError('Modbus exception: function=0x90, code=0x02')
            pending[address], pending[address + 1] = values
        def write(address, value):
            writes.append((address, value))
            if address == 0x1009:
                self.assertEqual(value, 0xA5A5)
                active.update(pending)
            else:
                self.assertIn(address, (0x1007, 0x1008, 0x100A))
                pending[address] = value
        bench.multi, bench.write = multi, write
        bench.read = lambda address, count=1: [active[address + i] for i in range(count)]
        bench.restore_temperature(0)
        self.assertEqual(active, {0x1003: 0x3F00, 0x1004: 0, 0x1007: 113, 0x1008: 1, 0x100A: 0})
        self.assertIn((0x1007, 113), writes)
        self.assertIn((0x1008, 1), writes)

    def test_fault_history_is_enumerated_and_not_hidden_by_adc_recovery(self):
        bench = self.bench(channels=[0, 1, 2, 3])
        bench.saved = {'snapshot': True}
        selected = [1]
        def select(address, value):
            self.assertEqual(address, 0x4801)
            selected[0] = value
        def read(address, count=1):
            if address == 0x4800:
                return [3, selected[0], (0x0312, 0x0313, 0x0316)[selected[0]], 0x0B08, 0, 0, 13, 0, 5] + [0] * 6
            if address == 0x4810:
                return [0] * 16
            if address == 0x1530:
                return [0] * 7
            return [1, 4, 0, 0]  # Current ADC is healthy.
        bench.read = read
        bench.client.write_single_register = select
        baseline = bench.capture_health()
        self.assertEqual(selected[0], 1)
        self.assertEqual(len(baseline['fault_records']), 3)
        self.assertEqual(baseline['fault_records'][0]['code'], '0x0312')
        self.assertEqual(baseline['fault_records'][0]['last_reported_channels'], [3])
        self.assertEqual(baseline['current_adc'][0]['active_fault_categories'], 0)
        with self.assertRaisesRegex(AssertionError, 'baseline=3'):
            bench.health()
        self.assertEqual(selected[0], 1)

    def test_restore_report_validation_and_json_address_keys(self):
        temperature = [0, 0, 61, 0x3F00, 0, 0, 0, 48, 1, 0, 0]
        state = dict(temperature=[temperature] * 4, pwm=[10, 0, 1] * 4 + [0, 0, 0],
                     dac=[0] * 9, do=[0] * 6,
                     reserved={str(address): 0 for address in dtx.RESERVED})
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'report.json'
            path.write_text(json.dumps({'station': 1, 'original_settings': state}))
            station, loaded = dtx.load_restore_report(path)
            self.assertEqual(station, 1)
            self.assertEqual(set(loaded['reserved']), set(dtx.RESERVED))
            state['reserved']['8192'] = 1  # May not turn a report into an arbitrary write target.
            path.write_text(json.dumps({'station': 1, 'original_settings': state}))
            with self.assertRaisesRegex(AssertionError, 'reserved'):
                dtx.load_restore_report(path)


if __name__ == '__main__':
    unittest.main()
