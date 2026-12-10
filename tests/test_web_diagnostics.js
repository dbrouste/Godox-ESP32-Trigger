/* SPDX-License-Identifier: GPL-3.0-or-later */
'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const html = fs.readFileSync(path.join(__dirname, '..', 'web', 'index.html'), 'utf8');
const source = [...html.matchAll(/<script(?:\s[^>]*)?>([\s\S]*?)<\/script>/gi)]
  .map(match => match[1]).join('\n');
assert.ok(source, 'The actual web control script must exist');
const script = new vm.Script(source, { filename: 'web/index.html' });

function createPage() {
  const nodes = new Map();
  function element(id = Symbol()) {
    if (!nodes.has(id)) {
      nodes.set(id, {
        id, textContent: '', innerHTML: '', value: '', style: {}, className: '',
        classList: { toggle() {} }, appendChild() {}, closest() { return null; }
      });
    }
    return nodes.get(id);
  }
  const context = vm.createContext({
    TextEncoder, TextDecoder, navigator: {}, window: { isSecureContext: true }, alert() {},
    document: {
      activeElement: { id: '' }, getElementById: element, createElement: () => element(),
      querySelectorAll: () => []
    },
    setTimeout: (fn, ms) => setTimeout(fn, Math.min(ms, 1)),
    setInterval: () => 0, clearInterval() {}
  });
  script.runInContext(context);
  vm.runInContext(`
    let testLogs = [], testRenders = 0, testRefreshes = 0;
    log = message => testLogs.push(message);
    renderState = () => testRenders++;
    refreshTargets = () => testRefreshes++;
  `, context);
  function configureDevice(status, id = 'Godox-C3-test') {
    const encoded = new TextEncoder().encode(JSON.stringify(status));
    const statusCharacteristic = { readValue: async () => new DataView(encoded.buffer) };
    const service = {
      getCharacteristic: async uuid => uuid.includes('8002') ? statusCharacteristic : {}
    };
    const device = {
      id, name: 'Godox-C3', addEventListener() {}, removeEventListener() {}, gatt: {
        connected: true, connect: async () => ({ getPrimaryService: async () => service })
      }
    };
    context.testDevice = device;
    return device;
  }
  return {
    context,
    run: code => vm.runInContext(code, context),
    apply: status => vm.runInContext(`applyStatusJson(${JSON.stringify(status)})`, context),
    logs: () => vm.runInContext('testLogs.slice()', context),
    async reconnect(status, requestedArm = true) {
      configureDevice(status);
      vm.runInContext(`bleDevice = testDevice; armedViaBle = ${requestedArm};`, context);
      await vm.runInContext('connectBleGatt()', context);
    },
    async selectDevice(status, id) {
      const device = configureDevice(status, id);
      context.navigator.bluetooth = { requestDevice: async () => device };
      await vm.runInContext('toggleBle()', context);
    }
  };
}

function status(overrides = {}) {
  return {
    diag: 1, up: 5000, reset: 'power_on', err: 'ESP_OK', cmd_err: 'ESP_OK',
    armed: 0, busy: 0, fault: 0, nt: 0, ...overrides
  };
}
function count(page, text) { return page.logs().filter(line => line.includes(text)).length; }

const tests = [
  ['old firmware keeps the original state and target refresh behavior', () => {
    const page = createPage();
    page.apply({ armed: 1, busy: 0, nt: 2 });
    page.apply({ scan: 1, nt: 2 });
    page.apply({ scan: 0, nt: 2 });
    assert.equal(page.run('devState.armed'), 1);
    assert.equal(page.run('testRefreshes'), 2);
    assert.equal(page.run('testRenders'), 3);
    assert.equal(page.logs().length, 0);
  }],
  ['first uptime sets a baseline without claiming a restart', () => {
    const page = createPage();
    page.apply(status({ up: 1234, reset: 'panic' }));
    assert.equal(page.run('diagnosticUptime'), 1234);
    assert.equal(count(page, '设备重启'), 0);
    assert.equal(count(page, '设备复位来源：异常崩溃 (panic)'), 1);
  }],
  ['actual BLE reconnect detects uptime rollback and reports reset reason', async () => {
    const page = createPage();
    page.apply(status());
    await page.reconnect(status({ up: 800, reset: 'task_wdt' }));
    assert.equal(count(page, '设备重启'), 1);
    assert.equal(count(page, '任务看门狗 (task_wdt)'), 1);
    assert.equal(count(page, '待命未保持'), 0);
    assert.equal(page.run('armedViaBle'), false);
    assert.equal(page.run('pendingArmDiagnostic'), false);
  }],
  ['actual BLE reconnect preserves ARM intent and diagnoses failure at equal uptime', async () => {
    const page = createPage();
    page.apply(status());
    await page.reconnect(status({ err: 'ESP_FAIL' }));
    assert.equal(count(page, '待命未保持'), 1);
    assert.equal(count(page, '设备任务错误：ESP_FAIL'), 1);
    assert.equal(count(page, '设备重启'), 0);
    page.apply(status({ up: 6000, err: 'ESP_FAIL' }));
    assert.equal(count(page, '待命未保持'), 1);
    assert.equal(count(page, '设备任务错误：ESP_FAIL'), 1);
  }],
  ['ARM diagnosis waits for the job to finish', async () => {
    const page = createPage();
    page.apply(status());
    await page.reconnect(status({ up: 6000, busy: 1 }));
    assert.equal(page.run('pendingArmDiagnostic'), true);
    assert.equal(count(page, '待命未保持'), 0);
    page.apply(status({ up: 6500 }));
    assert.equal(count(page, '待命未保持'), 1);
    assert.equal(page.run('pendingArmDiagnostic'), false);
  }],
  ['successful ARM state does not report failure', async () => {
    const page = createPage();
    page.apply(status());
    await page.reconnect(status({ up: 6000, armed: 1 }));
    assert.equal(count(page, '待命未保持'), 0);
    assert.equal(page.run('pendingArmDiagnostic'), false);
  }],
  ['stable polling logs each unchanged error only once', () => {
    const page = createPage();
    for (let up = 5000; up < 8000; up += 500) {
      page.apply(status({ up, err: 'ESP_FAIL', cmd_err: 'ESP_ERR_INVALID_STATE' }));
    }
    assert.equal(count(page, '设备任务错误：ESP_FAIL'), 1);
    assert.equal(count(page, '命令未受理：ESP_ERR_INVALID_STATE'), 1);
    assert.equal(count(page, '设备重启'), 0);
  }],
  ['a repeated error after recovery is logged as a new change', () => {
    const page = createPage();
    page.apply(status({ err: 'ESP_FAIL' }));
    page.apply(status({ up: 6000 }));
    page.apply(status({ up: 7000, err: 'ESP_FAIL' }));
    assert.equal(count(page, '设备任务错误：ESP_FAIL'), 2);
  }],
  ['command rejection is separate from the final task error', () => {
    const page = createPage();
    page.apply(status({ cmd_err: 'ESP_ERR_INVALID_ARG' }));
    assert.equal(count(page, '命令未受理：ESP_ERR_INVALID_ARG'), 1);
    assert.equal(count(page, '设备任务错误'), 0);
    assert.equal(count(page, '待命未保持'), 0);
  }],
  ['old firmware reconnect does not fabricate diagnostic evidence', async () => {
    const page = createPage();
    await page.reconnect({ armed: 0, busy: 0, nt: 0 });
    assert.equal(count(page, '设备重启'), 0);
    assert.equal(count(page, '待命未保持'), 0);
    assert.equal(page.run('pendingArmDiagnostic'), false);
  }],
  ['zero uptime is a valid restart reading', () => {
    const page = createPage();
    page.apply(status());
    page.apply(status({ up: 0, reset: 'unknown' }));
    assert.equal(count(page, '设备重启'), 1);
    assert.equal(count(page, '未知 (unknown)'), 1);
  }],
  ['invalid uptime cannot create a restart claim', () => {
    const page = createPage();
    page.apply(status());
    page.apply(status({ up: '0' }));
    page.run('applyStatusJson({diag:1,up:NaN})');
    page.run('applyStatusJson({diag:1,up:-1})');
    assert.equal(count(page, '设备重启'), 0);
    assert.equal(page.run('diagnosticUptime'), 5000);
  }],
  ['uptime above uint32 is compared without truncation', () => {
    const page = createPage();
    page.apply(status({ up: 4294967295 }));
    page.apply(status({ up: 4294968295 }));
    assert.equal(count(page, '设备重启'), 0);
    assert.equal(page.run('diagnosticUptime'), 4294968295);
  }],
  ['a restart during a busy ARM check is not later relabeled as an ARM failure', async () => {
    const page = createPage();
    page.apply(status());
    await page.reconnect(status({ up: 1000, busy: 1, reset: 'software' }));
    page.apply(status({ up: 1500 }));
    assert.equal(count(page, '设备重启'), 1);
    assert.equal(count(page, '待命未保持'), 0);
    assert.equal(page.run('pendingArmDiagnostic'), false);
  }],
  ['selecting another BLE device clears its uptime and error history', async () => {
    const page = createPage();
    page.apply(status({ up: 10000, err: 'ESP_FAIL', cmd_err: 'ESP_ERR_INVALID_ARG', fault: 1 }));
    page.run('bleDevice = {id:"previous-device",removeEventListener(){}}');
    await page.selectDevice(status({ up: 1000, err: 'ESP_FAIL', cmd_err: 'ESP_ERR_INVALID_ARG', fault: 1 }), 'new-device');
    assert.equal(count(page, '设备重启'), 0);
    assert.equal(count(page, '设备复位来源'), 2);
    assert.equal(count(page, '设备任务错误：ESP_FAIL'), 2);
    assert.equal(count(page, '命令未受理：ESP_ERR_INVALID_ARG'), 2);
    assert.equal(count(page, 'RF 故障状态'), 2);
    assert.equal(page.run('diagnosticUptime'), 1000);
  }],
  ['RF fault is reported only when it changes to the fault state', () => {
    const page = createPage();
    page.apply(status({ fault: 1 }));
    page.apply(status({ up: 6000, fault: 1 }));
    assert.equal(count(page, 'RF 故障状态'), 1);
    page.apply(status({ up: 7000, fault: 0 }));
    page.apply(status({ up: 8000, fault: 1 }));
    assert.equal(count(page, 'RF 故障状态'), 2);
  }]
];

(async () => {
  for (const [name, test] of tests) {
    await test();
    process.stdout.write(`PASS ${name}\n`);
  }
  process.stdout.write(`${tests.length} web diagnostics tests passed\n`);
})().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
