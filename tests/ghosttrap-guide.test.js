'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

const scope = vm.createContext({});
scope.window = scope;
for (const name of ['icons', 'guide-pages', 'guide', 'readings']) {
  const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
  vm.runInContext(readFileSync(file, 'utf8'), scope, { filename: file });
}
const { guidePages, guideExample } = scope.Ghost;

test('Every lesson has an example with no active controls.', () => {
  assert.equal(guidePages.length, 24);
  const seen = new Set();
  for (const [index, page] of guidePages.entries()) {
    const title = page.split('\n')[0];
    const html = guideExample(index);
    assert.match(html, /<figcaption>/, title);
    assert.match(html, /class="example-key /, title);
    assert.doesNotMatch(html, /<button|data-act=|data-tip=|undefined|NaN/, title);
    assert.ok(!seen.has(html), title);
    seen.add(html);
  }
});

test('The lesson examples use the Tab5 controls and readings.', () => {
  const samples = [
    'Card ready', 'Live view', '1 min test', 'Use timer', 'Save sound clips', '00:00:24',
    '10 s', 'Stop and save', '19:31:00', '19:31:10', 'At trigger', '69 dB',
    '55%', '15 dB', '36 / 100', 'Play 0.5x', '20% motion', '102 mg',
    '3137 mW', 'Sensor connected', '20.9 C', '1250 mm', '26.7 C', '550 mm',
  ];
  assert.equal(samples.length, guidePages.length);
  samples.forEach((text,i) => assert.ok(guideExample(i).includes(text), text));
  for (const label of ['Timeline', 'Play sound', 'View photo']) {
    assert.ok(guideExample(9).includes(label), label);
  }
});
