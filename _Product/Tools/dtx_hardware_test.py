#!/usr/bin/env python3
"""DTX post-flash bench tests. Default run writes sensor settings and outputs.

python dtx_hardware_test.py --port COM23
python dtx_hardware_test.py --port COM23 --ambient 25.0
Use --read-only for diagnostics without any register writes.
"""
from __future__ import annotations

import argparse
import csv
import json
import math
import re
import statistics
import struct
import sys
import time
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

from modbus_rtu_test_menu import ModbusError, ModbusRtuClient, float32_from_registers
from product_register_addresses import adc_diagnostic_address

PRODUCT = Path(__file__).resolve().parents[1]
SENSOR_CODES = (11, 15, 23, 26, 46, 48, 58, 62, 80, 84, 93, 100, 101, 102,
                113, 114, 115, 116, 117, 120, 121, 122, 123, 124)
RESERVED = (0x490D, 0x490E, 0x490F, 0x4915, 0x4916, 0x4917,
            0x491C, 0x491D, 0x491E, 0x491F)


def utc():
    return datetime.now(timezone.utc).isoformat()


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def exception_code(exc):
    # Match only a validated Modbus exception, never a timeout/CRC message.
    match = re.search(r'Modbus exception:.*code=0x([0-9A-Fa-f]{2})', str(exc))
    return int(match[1], 16) if match else None


def u32(words):
    return words[0] << 16 | words[1]


def signed16(value):
    return value - 65536 if value & 0x8000 else value


def dac_code(mv, minimum, maximum):
    return minimum + ((maximum - minimum) * mv + 500) // 1000


def pv_word(pv):
    if math.isnan(pv):
        return 0
    scaled = pv * 10
    if scaled >= 32767:
        return 32767
    if scaled <= -32768:
        return -32768
    return int(scaled + (0.5 if scaled >= 0 else -0.5))


class SkipTest(Exception):
    pass


class DtxClient(ModbusRtuClient):
    transaction_stream = None

    def _exchange(self, request_pdu, expected_function):
        record = {'utc': utc(), 'slave': self.slave_id, 'request_pdu': request_pdu.hex().upper()}
        try:
            response = super()._exchange(request_pdu, expected_function)
            record['response'] = response.hex().upper()
            return response
        except Exception as exc:
            record['error'] = str(exc)
            raise
        finally:
            if self.transaction_stream:
                self.transaction_stream.write(json.dumps(record) + '\n')
                self.transaction_stream.flush()

    def read_input_registers(self, address, count):
        if not 1 <= count <= 125:
            raise ValueError('FC04 count must be 1..125')
        response = self._exchange(struct.pack('>BHH', 4, address, count), 4)
        check(response[2] == count * 2, 'FC04 byte count mismatch')
        return list(struct.unpack(f'>{count}H', response[3:]))


class Bench:
    def __init__(self, client, args):
        self.client, self.args = client, args
        self.results = []
        self.saved = None
        self.mutated = False
        self.health_observations = []

    def read(self, address, count=1):
        return self.client.read_holding_registers(address, count)

    def write(self, address, value):
        # A timeout is indeterminate: do not blindly repeat a write.
        self.mutated = True
        self.client.write_single_register(address, value)

    def multi(self, address, values):
        self.mutated = True
        self.client.write_multiple_registers(address, list(values))

    def case(self, name, action):
        started = time.monotonic()
        try:
            detail = action()
            status = 'PASS'
        except SkipTest as exc:
            status, detail = 'SKIP', str(exc)
        except AssertionError as exc:
            status, detail = 'FAIL', str(exc)
        except Exception as exc:
            status, detail = 'ERROR', f'{type(exc).__name__}: {exc}'
        row = dict(name=name, status=status, detail=detail,
                   seconds=round(time.monotonic() - started, 3), utc=utc())
        self.results.append(row)
        print(f"[{status}] {name}: {json.dumps(detail, ensure_ascii=False)}", flush=True)
        return status == 'PASS'

    def skip(self, name, reason):
        def action():
            raise SkipTest(reason)
        self.case(name, action)

    def expected_exception(self, action, expected):
        try:
            action()
        except ModbusError as exc:
            check(exception_code(exc) == expected, f'Expected exception {expected:02X}, got {exc}')
            return f'exception 0x{expected:02X}'
        raise AssertionError(f'Expected exception 0x{expected:02X}; request was accepted')

    def wait_equal(self, address, expected, timeout=None):
        deadline = time.monotonic() + (timeout or self.args.sample_timeout)
        while True:
            actual = self.read(address, len(expected))
            if actual == list(expected):
                return actual
            if time.monotonic() >= deadline:
                raise AssertionError(f'{address:04X}h expected {expected}, got {actual}')
            time.sleep(0.2)

    def command_when_ready(self, action):
        # Configuration setters/Apply may return 04 while prior events drain.
        # Retry only an explicit device rejection, never a lost response.
        deadline = time.monotonic() + self.args.sample_timeout
        while True:
            try:
                action()
                return
            except ModbusError as exc:
                if exception_code(exc) != 4 or time.monotonic() >= deadline:
                    raise
                time.sleep(0.2)

    def set_sensor(self, channel, code, multiple=False):
        action = (lambda: self.multi(0x1100 + channel, [code])) if multiple else (
            lambda: self.write(0x1100 + channel, code))
        self.command_when_ready(action)
        self.wait_equal(0x1100 + channel, [code])
        self.wait_equal(0x1007 + channel * 0x10, [code])

    def apply_temperature(self, channel):
        self.command_when_ready(lambda: self.write(0x1009 + channel * 0x10, 0xA5A5))

    def configure_short_tc(self, channel, cjc):
        self.set_sensor(channel, 48)
        base = 0x1000 + channel * 0x10
        self.write(base + 8, cjc)
        self.write(base + 10, 0)  # Zero offset makes the short-circuit expectation explicit.
        self.apply_temperature(channel)
        self.wait_equal(base + 8, [cjc])
        time.sleep(self.args.settle)

    def samples(self, channel):
        count_address = adc_diagnostic_address(channel, 0x11)
        previous = u32(self.read(count_address, 2))
        deadline = time.monotonic() + self.args.sample_timeout
        rows = []
        while len(rows) < self.args.samples:
            time.sleep(self.args.sample_interval)
            count = u32(self.read(count_address, 2))
            if count != previous:
                words = self.read(0x1000 + channel * 0x10, 11)
                # Count advancement proves liveness, not an atomic ADC/PV snapshot.
                check(words[2] == 61, f'CH{channel} input_error={words[2]}, registers={words}')
                pv, filtered = float32_from_registers(words[:2]), float32_from_registers(words[5:7])
                check(math.isfinite(pv) and math.isfinite(filtered), 'Non-finite PV')
                rows.append(dict(sequence=count, pv=pv, filtered_pv=filtered))
                previous = count
                deadline = time.monotonic() + self.args.sample_timeout
            if time.monotonic() >= deadline:
                raise AssertionError(f'CH{channel}: successful ADC sample counter stopped')
        return rows

    def snapshot(self):
        # Complete the snapshot before permitting any mutation.
        state = dict(temperature=[self.read(0x1000 + ch * 0x10, 11) for ch in range(4)],
                     pwm=self.read(0x1300, 15), dac=self.read(0x1400, 9),
                     do=self.read(0x1510, 6), reserved={a: self.read(a)[0] for a in RESERVED})
        if not self.args.read_only:
            check(state['pwm'][14] == state['dac'][6] == state['do'][3] == 0,
                  'Pending output settings exist. Reboot before running this bench test.')
        self.saved = state
        return state

    def identity(self):
        version = self.read(0x2000, 9)
        check(self.client.read_input_registers(0x2000, 9) == version, 'FC03/04 version mismatch')
        station = self.read(0x1540, 4)
        # 1208h is a write-only Apply key: a read spanning it is illegal.
        serial = self.read(0x1200, 8) + [None] + self.read(0x1209, 3)
        check(station[0] in (1, 2) and station[3] == 0, f'Station GPIO not ready: {station}')
        check(station[0] == (station[1] & 1) + 1, f'Station GPIO decode mismatch: {station}')
        check(serial[6] == self.client.slave_id, 'FC0 Active unit ID does not match connected slave')
        baud_codes = {4800: 0, 9600: 1, 19200: 2, 38400: 3, 57600: 4,
                      115200: 5, 230400: 6, 921600: 7}
        if self.args.baud in baud_codes:
            check(serial[0] == baud_codes[self.args.baud], 'FC0 baud register disagrees with connected link')
        return dict(version=version, station=station, serial=serial,
                    baud=self.args.baud, mode=self.args.mode)

    def inventory(self):
        data, errors = {}, []
        with (PRODUCT / 'RegisterMap/register_map.csv').open(newline='', encoding='utf-8') as source:
            rows = list(csv.DictReader(source))
        for row in rows:
            if row['Access'] == 'W':
                continue
            address, count = int(row['ModbusAddress'], 16), int(row['RegisterCount'])
            try:
                data[f'{address:04X}h'] = self.read(address, count)
            except Exception as exc:
                errors.append(f'{address:04X}h {row["MemberName"]}: {exc}')
        # Retain successful reads even if another mapping fails.
        self.inventory_data = data
        check(not errors, 'Register map read failures: ' + '; '.join(errors))
        return dict(readable_entries=len(data))

    def adc(self, channel):
        words = self.read(adc_diagnostic_address(channel), 64)
        check(words[0] == 1, f'CH{channel} ADC not initialized')
        check(words[3] == 0, f'CH{channel} active ADC faults=0x{words[3]:04X}')
        before = u32(words[17:19])
        deadline = time.monotonic() + self.args.sample_timeout
        while u32(self.read(adc_diagnostic_address(channel, 17), 2)) == before:
            check(time.monotonic() < deadline, f'CH{channel} ADC counter not advancing')
            time.sleep(0.2)
        return dict(initialized=words[0], device_id=words[1], samples=before,
                    active_faults=words[3], crc_errors=u32(words[27:29]),
                    transport_errors=u32(words[29:31]), registers=words)

    def sensor_cycle(self, channel):
        codes = SENSOR_CODES if self.args.all_sensors else (46, 93, 113, 121, 124, 62, 48)
        for index, code in enumerate(codes):
            self.set_sensor(channel, code, multiple=bool(index % 2))
        # Input errors on RTD/current with a TC short are not accuracy failures.
        return dict(channel=channel, accepted_types=list(codes), scope='Active type readback + normal event dispatch')

    def temperature_pending(self, channel):
        base = 0x1000 + channel * 0x10
        before = self.read(base, 11)
        self.write(base + 7, 62)
        self.wait_equal(0x1100 + channel, [before[7]])
        target_filter = [0x3F80, 0] if before[3:5] == [0x4000, 0] else [0x4000, 0]
        self.multi(base + 3, target_filter)  # Stage a filter different from Active.
        self.set_sensor(channel, 46)
        check(self.read(base + 3, 2) == before[3:5], 'Immediate type command applied a Pending filter')
        self.apply_temperature(channel)
        self.wait_equal(base + 3, target_filter)
        self.wait_equal(0x1100 + channel, [46])  # Staged Off must not reappear.
        self.multi(base + 3, before[3:5])
        self.apply_temperature(channel)
        return 'Canonical Sensor Type stays Pending; immediate alias preserves Pending filter without stale type rollback'

    def short_tc(self, channel):
        self.configure_short_tc(channel, 1)
        rows = self.samples(channel)
        mean = statistics.mean(row['pv'] for row in rows)
        check(-20 <= mean <= 85, f'CH{channel} shorted TC PV outside TMP20 range: {mean}')
        if self.args.ambient is not None:
            check(abs(mean - self.args.ambient) <= self.args.cjc_tolerance,
                  f'CH{channel} PV {mean:.3f} vs ambient {self.args.ambient:.3f}')
        self.short_means[channel] = mean
        return dict(mean_c=mean, samples=rows, ambient_reference=self.args.ambient,
                    scope='Shorted TC-K PV with internal CJC; not an independent raw CJC read')

    def cjc_disabled(self, channel):
        self.configure_short_tc(channel, 0)
        rows = self.samples(channel)
        mean = statistics.mean(row['pv'] for row in rows)
        check(abs(mean) <= self.args.zero_tolerance, f'Shorted TC with CJC off: {mean:.3f} C')
        self.configure_short_tc(channel, 1)
        return dict(mean_without_cjc=mean, tolerance_c=self.args.zero_tolerance, samples=rows)

    def pv_alias(self, channel):
        before = float32_from_registers(self.read(0x1005 + channel * 0x10, 2))
        alias = signed16(self.read(0x4908 + channel)[0])
        after = float32_from_registers(self.read(0x1005 + channel * 0x10, 2))
        check(math.isfinite(before) and math.isfinite(after), 'Non-finite canonical PV')
        lo, hi = sorted((pv_word(before), pv_word(after)))
        # Separate requests may see adjacent samples. Allow one 0.1-unit step.
        check(lo - 1 <= alias <= hi + 1, f'PV alias {alias} vs canonical {before}/{after}')
        return dict(pv_before=before, alias=alias, alias_pv=alias / 10, pv_after=after)

    def channel_spread(self):
        if len(self.short_means) < 2:
            raise SkipTest('At least two successful shorted TC channels are required')
        spread = max(self.short_means.values()) - min(self.short_means.values())
        check(spread <= self.args.channel_tolerance, f'Channel temperature spread {spread:.3f} C')
        return dict(mean_c=self.short_means, spread_c=spread)

    def reserved(self):
        for start, count in ((0x490D, 3), (0x4915, 3), (0x491C, 4)):
            values = [(0xA55A ^ (start + i)) & 0xFFFF for i in range(count)]
            self.multi(start, values)
            check(self.read(start, count) == values, f'FC10 RAM readback at {start:04X}h')
            check(self.client.read_input_registers(start, count) == values, 'FC04 RAM mismatch')
        self.write(0x490D, 0x1234)
        check(self.read(0x490D) == [0x1234], 'FC06 RAM mismatch')
        return 'FC03/04/06/10 exercised on reserved RAM'

    def period(self, channel):
        old_dac = self.read(0x1400, 4)
        for period in (10, 1000, 10000):
            self.write(0x4918 + channel, period)
            self.wait_equal(0x1300 + channel * 3, [period])
            self.wait_equal(0x4918 + channel, [period])
        check(self.read(0x1400, 4) == old_dac, 'Period-only write changed DAC')
        return '10/1000/10000 ms, immediate aliases; DAC unchanged'

    def mv(self, channel):
        for mv in (0, 250, 500, 750, 1000):
            self.write(0x4910 + channel, mv)
            self.wait_equal(0x1301 + channel * 3, [mv])
            expected = dac_code(mv, self.args.dac_min[channel], self.args.dac_max[channel])
            self.wait_equal(0x1400 + channel, [expected])
        return dict(mv=[0, 250, 500, 750, 1000], scope='PWM/DAC command readback, not electrical measurement')

    def outputs_batch(self):
        values = [0, 250, 500, 1000]
        self.multi(0x4910, values)
        self.wait_equal(0x4910, values)
        expected = [dac_code(v, self.args.dac_min[ch], self.args.dac_max[ch]) for ch, v in enumerate(values)]
        self.wait_equal(0x1400, expected)
        periods = [100, 200, 500, 1000]
        self.multi(0x4918, periods)
        self.wait_equal(0x4918, periods)
        return dict(mv=values, dac=expected, periods=periods)

    def do(self):
        for mask in (0, 1, 2, 4, 8, 15, 5, 10, 0):
            self.write(0x4914, mask)
            self.wait_equal(0x1510, [mask])
            self.wait_equal(0x4914, [mask])
        return 'DO masks 0/1/2/4/8/15/5/10/0; logical readback only'

    def digital_inputs(self):
        before = self.read(0x1500)[0]
        alias = self.read(0x490C)[0]
        after = self.read(0x1500)[0]
        check(all(0 <= value <= 15 for value in (before, alias, after)), 'DI upper bits set')
        if alias not in (before, after):
            raise SkipTest(f'DI changed between reads; cannot compare a stable mask: {before}/{alias}/{after}')
        return dict(before=before, alias=alias, after=after)

    def canonical_outputs(self):
        # PWM: Pending values must not become Active until 130Ch Apply.
        old = self.read(0x1300, 3)
        new = 300 if old[0] != 300 else 400
        self.write(0x1300, new)
        check(self.read(0x1300)[0] == old[0], 'PWM changed before Apply')
        check(self.read(0x130E)[0] & 1, 'PWM Pending bit missing')
        self.write(0x130C, 0xA5A5)
        self.wait_equal(0x4918, [new])
        old_dac = self.read(0x1400)[0]
        new_dac = old_dac ^ 0x1234
        self.write(0x1400, new_dac)
        check(self.read(0x1400)[0] == old_dac, 'DAC changed before Apply')
        self.write(0x1404, 0xA5A5)
        self.wait_equal(0x1400, [new_dac])
        old_do = self.read(0x1510)[0]
        self.write(0x1510, old_do ^ 1)
        check(self.read(0x1510)[0] == old_do, 'DO changed before Apply')
        self.write(0x1511, 0xA5A5)
        self.wait_equal(0x4914, [old_do ^ 1])
        return 'Canonical PWM/DAC/DO retain Pending/Apply semantics'

    def negative(self):
        for address, value in ((0x4910, 1001), (0x4918, 0), (0x4918, 10001),
                               (0x490C, 16), (0x4914, 16), (0x1100, 95)):
            self.expected_exception(lambda a=address, v=value: self.write(a, v), 3)
        self.expected_exception(lambda: self.read(0x1103, 2), 2)
        self.expected_exception(lambda: self.read(0x4820), 2)
        self.expected_exception(lambda: self.write(0x2000, 1), 2)
        before = self.read(0x4910, 4)
        self.expected_exception(lambda: self.multi(0x4910, [123, 234, 345, 1001]), 3)
        check(self.read(0x4910, 4) == before, 'Invalid FC10 partially changed outputs')
        types = self.read(0x1100, 4)
        self.expected_exception(lambda: self.multi(0x1100, [48, 48, 48, 95]), 3)
        check(self.read(0x1100, 4) == types, 'Invalid sensor FC10 partially applied')
        return 'Illegal values/addresses rejected; invalid FC10 has no partial change'

    def capture_health(self):
        faults = self.read(0x4800, 15)
        system = self.read(0x4810, 16)
        lv = self.read(0x1530, 7)
        records = []
        def decode(words):
            code, detail = words[2], words[3]
            names = {0x0310: 'ADC Communication', 0x0311: 'ADC Integrity',
                     0x0312: 'ADC Reference', 0x0313: 'ADC Conversion',
                     0x0314: 'ADC Input Voltage', 0x0315: 'ADC Internal',
                     0x0316: 'ADC Stale/Offline'}
            record = dict(code=f'0x{code:04X}', name=names.get(code, 'See firmware FaultCode'),
                          detail=f'0x{detail:04X}', event_id=u32(words[5:7]),
                          occurrence_count=u32(words[7:9]))
            if 0x0310 <= code <= 0x0316:
                record['device_mask'] = detail & 0xFF
                record['last_reported_channels'] = [ch for ch in range(4) if detail & (1 << ch)]
                record['folded_subcause'] = detail >> 8
            return record
        if faults[0] and self.saved and not self.args.read_only:
            # Selector writes only; restore the previous selection even on failure.
            try:
                for index in range(min(faults[0], 16)):
                    self.client.write_single_register(0x4801, index)
                    records.append(decode(self.read(0x4800, 15)))
            finally:
                self.client.write_single_register(0x4801, faults[1])
        elif faults[0]:
            records.append(decode(faults))
        live_adc = []
        for channel in self.args.channels:
            words = self.read(adc_diagnostic_address(channel), 4)
            live_adc.append(dict(channel=channel, initialized=words[0],
                                 status=words[2], active_fault_categories=words[3]))
        observation = dict(utc=utc(), faults=faults, fault_records=records,
                           system=system, low_voltage=lv, current_adc=live_adc,
                           all_faults_enumerated=bool(self.saved and not self.args.read_only))
        self.health_observations.append(observation)
        return observation

    def health(self):
        observation = self.capture_health()
        faults, system, lv = (observation[key] for key in ('faults', 'system', 'low_voltage'))
        check(not any(lv[:3]), f'Low voltage active/raw/latched: {lv[:3]}')
        check(system[15] == 0, f'Safety output inhibited; registers={system}')
        baseline = self.health_observations[0]['faults'][0]
        check(faults[0] == 0, f'FaultService active/retained count={faults[0]} (baseline={baseline}); '
              f'fault_records={observation["fault_records"]}; current_adc={observation["current_adc"]}. '
              'Current ADC recovery does not automatically clear retained FaultService records.')
        return observation

    def monitor(self):
        start = time.monotonic()
        first = [u32(self.read(adc_diagnostic_address(ch, 17), 2)) for ch in self.args.channels]
        frames = 0
        while time.monotonic() - start < self.args.duration:
            check(len(self.read(0x4908, 24)) == 24, 'Compatibility block length mismatch')
            frames += 1
        final = [u32(self.read(adc_diagnostic_address(ch, 17), 2)) for ch in self.args.channels]
        check(all(a != b for a, b in zip(first, final)), 'ADC stalled during communication load')
        return dict(seconds=round(time.monotonic() - start, 2), successful_frames=frames,
                    sample_counters_before=first, sample_counters_after=final)

    def restore(self):
        if not self.saved or not self.mutated:
            return
        # Restore MV first (it also changes DAC), then exact raw DAC codes last.
        def restore_mv():
            self.multi(0x4910, [self.saved['pwm'][ch * 3 + 1] for ch in range(4)])
        def restore_pwm():
            self.multi(0x1300, self.saved['pwm'][:12] + [0xA5A5])
            self.wait_equal(0x1300, self.saved['pwm'][:12])
        def restore_dac():
            self.multi(0x1400, self.saved['dac'][:4] + [0xA5A5])
            self.wait_equal(0x1400, self.saved['dac'][:4])
        def restore_do():
            self.multi(0x1510, [self.saved['do'][0], 0xA5A5])
            self.wait_equal(0x1510, self.saved['do'][:1])
        # Independent cleanup paths: one failure must not prevent later restores.
        self.case('restore.MV', restore_mv)
        self.case('restore.PWM', restore_pwm)
        self.case('restore.DAC', restore_dac)
        self.case('restore.DO', restore_do)
        for channel in self.args.channels:
            self.case(f'restore.CH{channel}.temperature', lambda ch=channel: self.restore_temperature(ch))
        for address in RESERVED:
            self.case(f'restore.{address:04X}h',
                      lambda a=address: (self.write(a, self.saved['reserved'][a]),
                                        self.wait_equal(a, [self.saved['reserved'][a]])))

    def restore_temperature(self, channel):
        words = self.saved['temperature'][channel]
        base = 0x1000 + channel * 0x10
        self.multi(base + 3, words[3:5])
        self.write(base + 10, words[10])
        # Firmware supports single Sensor Type and CJC writes, or a three-word
        # Sensor Type+CJC+Apply FC10. A two-word write at +7 is not supported.
        self.write(base + 7, words[7])
        self.write(base + 8, words[8])
        self.apply_temperature(channel)
        self.wait_equal(base + 3, words[3:5])
        self.wait_equal(base + 7, words[7:9])
        self.wait_equal(base + 10, words[10:11])

    def run(self):
        self.short_means = {}
        self.case('identity.FC03_FC04_station', self.identity)
        ready = self.case('snapshot.before_test', self.snapshot)
        self.case('register_map.readable_entries', self.inventory)
        self.case('DI.mask_alias', self.digital_inputs)
        self.case('health.baseline_observation', self.capture_health)
        if not self.args.read_only and ready:
            try:
                for ch in self.args.channels:
                    self.case(f'CH{ch}.sensor_types.no_apply', lambda c=ch: self.sensor_cycle(c))
                    self.case(f'CH{ch}.sensor_pending_isolation', lambda c=ch: self.temperature_pending(c))
                    self.case(f'CH{ch}.short_TC_CJC_on', lambda c=ch: self.short_tc(c))
                    self.case(f'CH{ch}.short_TC_CJC_off', lambda c=ch: self.cjc_disabled(c))
                    self.case(f'CH{ch}.PV_int16_alias', lambda c=ch: self.pv_alias(c))
                    self.case(f'CH{ch}.ADC_liveness', lambda c=ch: self.adc(c))
                self.case('short_TC.channel_spread', self.channel_spread)
                self.case('reserved.FC03_04_06_10', self.reserved)
                for ch in self.args.channels:
                    self.case(f'CH{ch}.PWM_period.no_apply', lambda c=ch: self.period(c))
                    self.case(f'CH{ch}.MV_PWM_DAC.no_apply', lambda c=ch: self.mv(c))
                self.case('outputs.FC10_four_channels', self.outputs_batch)
                self.case('DO.no_apply', self.do)
                self.case('outputs.canonical_pending_apply', self.canonical_outputs)
                self.case('invalid_values_and_addresses', self.negative)
                self.case('health.after_tests', self.health)
                self.case('communication.endurance', self.monitor)
            finally:
                self.restore()
        else:
            self.skip('write_tests', '--read-only selected' if self.args.read_only else 'Snapshot failed; writes blocked')
            for ch in self.args.channels:
                self.case(f'CH{ch}.ADC_liveness', lambda c=ch: self.adc(c))
            self.case('health.read_only', self.health)
        for name, reason in (
            ('PV_DI.valid_write_overlay', 'Real sampling can overwrite before the next request; host unit tests cover temporary overlays.'),
            ('electrical.PWM_DAC_DO', 'Requires scope/meter or loopback. Command readback cannot prove pin voltage/current/duty.'),
            ('DI.external_toggle', 'Requires externally toggling DI0..3; no output-to-input loopback assumed.'),
            ('station.external_toggle', 'PIN85/PIN86 decode is read and checked; changing straps and rebooting requires manual action.'),
            ('WDT.reset', 'Requires a deliberate MCU foreground stall/debug action; no remote reset injection register.'),
            ('NVM.power_cycle', 'Requires power cycling and checking saved settings; runtime readback alone cannot prove persistence.'),
            ('FRAM.destructive_factory_test', 'Not run automatically: it destroys stored FRAM content.'),
            ('serial.baud_parity_protocol_switch', 'This run checks the selected link only; no automatic live baud/station/protocol change.'),
            ('FC1_USB_CAN_DipSW', 'DTX does not use these interfaces; not part of this bench test.'),
        ):
            self.skip(name, reason)


def four_codes(text):
    try:
        values = [int(part, 0) for part in text.split(',')]
    except ValueError as exc:
        raise argparse.ArgumentTypeError('Use four comma-separated integers') from exc
    if len(values) != 4 or any(not 0 <= v <= 65535 for v in values):
        raise argparse.ArgumentTypeError('Use four DAC codes in 0..65535')
    return values


def load_restore_report(path):
    """Validate a previous report before using any of its values for writes."""
    source = json.loads(path.read_text(encoding='utf-8-sig'))
    check(source.get('station') in (1, 2), 'Restore report must identify station 1 or 2')
    state = source.get('original_settings')
    check(isinstance(state, dict), 'Restore report has no original_settings')
    def words(values, length):
        return isinstance(values, list) and len(values) == length and all(
            type(value) is int and 0 <= value <= 65535 for value in values)
    temperature = state.get('temperature')
    check(isinstance(temperature, list) and len(temperature) == 4,
          'Restore report must contain four temperature channels')
    for channel in temperature:
        check(words(channel, 11), 'Invalid temperature register image')
        constant = float32_from_registers(channel[3:5])
        check(math.isfinite(constant) and 0 <= constant <= 60, 'Invalid saved filter constant')
        check(channel[7] in SENSOR_CODES and channel[8] <= 3, 'Invalid saved sensor/CJC')
        check(-2000 <= signed16(channel[10]) <= 2000, 'Invalid saved CJC offset')
    check(words(state.get('pwm'), 15) and words(state.get('dac'), 9) and words(state.get('do'), 6),
          'Invalid output register image')
    for ch in range(4):
        period, duty, mode = state['pwm'][ch * 3:ch * 3 + 3]
        check(10 <= period <= 10000 and duty <= 1000 and mode <= 1, 'Invalid saved PWM configuration')
    check(state['do'][0] <= 15, 'Invalid saved DO mask')
    check(isinstance(state.get('reserved'), dict), 'Missing reserved RAM snapshot')
    reserved = {int(key): value for key, value in state['reserved'].items()}
    check(set(reserved) == set(RESERVED) and all(type(v) is int and 0 <= v <= 65535 for v in reserved.values()),
          'Invalid reserved RAM addresses/values')
    state['reserved'] = reserved
    return source['station'], state


def parser():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--port', required=True, help='DUT COM port, e.g. COM23')
    p.add_argument('--slave', type=int, choices=(1, 2), help='Default: probe station 1 and 2; reject ambiguity')
    p.add_argument('--baud', type=int, default=921600)
    p.add_argument('--mode', choices=('rtu', 'ascii'), default='rtu')
    p.add_argument('--timeout', type=float, default=1.0)
    p.add_argument('--channels', default='0,1,2,3', help='Analog test channels, e.g. 0,1')
    p.add_argument('--read-only', action='store_true', help='No writes; diagnostics only')
    p.add_argument('--restore-report', type=Path,
                   help='Restore original_settings from a previous report.json; do not run tests')
    sensor_group = p.add_mutually_exclusive_group()
    sensor_group.add_argument('--all-sensors', dest='all_sensors', action='store_true',
                              help='Exercise all 24 firmware Sensor Type codes (default)')
    sensor_group.add_argument('--quick-sensors', dest='all_sensors', action='store_false',
                              help='Exercise seven representative types instead of all 24')
    p.set_defaults(all_sensors=True)
    p.add_argument('--ambient', type=float, help='Independent ambient/CJC reference in degC; otherwise plausibility only')
    p.add_argument('--cjc-tolerance', type=float, default=5.0)
    p.add_argument('--zero-tolerance', type=float, default=3.0)
    p.add_argument('--channel-tolerance', type=float, default=5.0)
    p.add_argument('--samples', type=int, default=5)
    p.add_argument('--sample-interval', type=float, default=0.2)
    p.add_argument('--sample-timeout', type=float, default=20.0)
    p.add_argument('--settle', type=float, default=4.0)
    p.add_argument('--duration', type=float, default=10.0, help='Communication load test duration in seconds')
    p.add_argument('--dac-min', type=four_codes, default=[0] * 4, help='Must match ProductDacConfig.h')
    p.add_argument('--dac-max', type=four_codes, default=[65535] * 4, help='Must match ProductDacConfig.h')
    p.add_argument('--trace', action='store_true', help='Print raw TX/RX frames')
    p.add_argument('--output-dir', type=Path, default=Path('dtx_test_reports'))
    return p


def connect(args, stream):
    found = []
    for station in ([args.slave] if args.slave else [1, 2]):
        client = DtxClient(args.port, slave_id=station, baud_rate=args.baud,
                           timeout_seconds=args.timeout, mode=args.mode, show_frames=args.trace)
        client.transaction_stream = stream
        try:
            client.read_holding_registers(0x2000, 9)
            found.append(station)
        except ModbusError:
            pass
        finally:
            client.close()
    if len(found) != 1:
        raise RuntimeError(f'Expected one DTX station, found {found}. Check port/baud/pin straps; specify --slave for a shared bus.')
    client = DtxClient(args.port, slave_id=found[0], baud_rate=args.baud,
                       timeout_seconds=args.timeout, mode=args.mode, show_frames=args.trace)
    client.transaction_stream = stream
    return client


def main(argv=None):
    p = parser()
    args = p.parse_args(argv)
    try:
        args.channels = [int(value) for value in args.channels.split(',')]
    except ValueError:
        p.error('--channels must contain integers 0..3')
    if not args.channels or len(set(args.channels)) != len(args.channels) or any(ch not in range(4) for ch in args.channels):
        p.error('--channels must contain unique channel numbers 0..3')
    if args.samples < 1 or any(not math.isfinite(getattr(args, name)) or getattr(args, name) <= 0 for name in
            ('timeout', 'sample_interval', 'sample_timeout', 'settle', 'duration', 'cjc_tolerance', 'zero_tolerance', 'channel_tolerance')):
        p.error('Sample count and timing/tolerance values must be positive and finite')
    if args.ambient is not None and not math.isfinite(args.ambient):
        p.error('--ambient must be finite')
    if any(lo > hi for lo, hi in zip(args.dac_min, args.dac_max)):
        p.error('--dac-min must not exceed --dac-max')
    restore_source = None
    if args.restore_report:
        if args.read_only:
            p.error('--restore-report cannot be combined with --read-only')
        try:
            restore_source = load_restore_report(args.restore_report)
        except (OSError, ValueError, AssertionError, TypeError, KeyError) as exc:
            p.error(f'Invalid restore report: {exc}')
    folder = args.output_dir / datetime.now().strftime('%Y%m%d_%H%M%S_%f')
    folder.mkdir(parents=True)
    print(f'DTX {args.port} / {args.baud} / {args.mode.upper()}; report: {folder.resolve()}')
    print('READ ONLY' if args.read_only else 'BENCH WRITES: sensor types/CJC and PWM/DAC/DO will change. Start just after reboot; settings restored in finally.')
    client = bench = None
    report = {'started_utc': utc(), 'arguments': {k: str(v) if isinstance(v, Path) else v for k, v in vars(args).items()}, 'results': []}
    exit_code = 2
    try:
        with (folder / 'transactions.jsonl').open('w', encoding='utf-8') as stream:
            try:
                client = connect(args, stream)
                bench = Bench(client, args)
                report['station'] = client.slave_id
                if restore_source:
                    station, state = restore_source
                    check(client.slave_id == station, 'Connected station differs from saved restore report')
                    check(bench.case('restore_report.target_identity', bench.identity), 'Target identity check failed')
                    bench.saved, bench.mutated = state, True
                    bench.restore()
                    bench.case('health.after_report_restore', bench.capture_health)
                else:
                    bench.run()
            finally:
                if client:
                    client.close()
        exit_code = 1 if any(row['status'] in ('FAIL', 'ERROR') for row in bench.results) else 0
    except KeyboardInterrupt:
        report['interrupted'] = True
        exit_code = 130
    except Exception as exc:
        report['fatal_error'] = f'{type(exc).__name__}: {exc}'
        print(report['fatal_error'], file=sys.stderr)
    finally:
        if bench:
            report['results'] = bench.results
            report['register_inventory'] = getattr(bench, 'inventory_data', {})
            report['original_settings'] = bench.saved
            report['health_observations'] = bench.health_observations
        report['finished_utc'] = utc()
        report['counts'] = dict(Counter(row['status'] for row in report['results']))
        report['exit_code'] = exit_code
        (folder / 'report.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
        with (folder / 'results.csv').open('w', newline='', encoding='utf-8-sig') as output:
            writer = csv.DictWriter(output, fieldnames=('name', 'status', 'seconds', 'detail'))
            writer.writeheader()
            for row in report['results']:
                writer.writerow({key: json.dumps(row[key], ensure_ascii=False) if key == 'detail' else row[key] for key in writer.fieldnames})
        print(f"Summary: {report['counts']}; exit={exit_code}; {folder.resolve()}")
    return exit_code


if __name__ == '__main__':
    raise SystemExit(main())
