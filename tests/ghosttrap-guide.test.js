'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

const scope = vm.createContext({});
scope.window = scope;
for (const name of ['icons', 'guide-pages', 'guide', 'readings', 'views']) {
  const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
  vm.runInContext(readFileSync(file, 'utf8'), scope, { filename: file });
}
const { createGuide, firstHunt, ghostLore, guidePages, guideExample } = scope.Ghost;

test('Each lesson explains its sensor names before using short forms.', () => {
  const terms = {
    PKE: 'psychokinetic energy', EVP: 'electronic voice phenomenon',
    RF: 'radio frequency', BLE: 'Bluetooth Low Energy', EMF: 'electromagnetic field',
    NCIR: 'non-contact infrared', ToF: 'time of flight',
  };
  const seen = new Set();
  for (const page of [...firstHunt, ...ghostLore, ...guidePages]) {
    const text = page.replace(/\s+/g, ' ');
    for (const [short, term] of Object.entries(terms)) {
      const first = text.indexOf(short);
      if (first < 0) continue;
      seen.add(short);
      assert.ok(text.slice(0, first).toLowerCase().includes(term.toLowerCase()), text);
    }
    for (const [model, name] of Object.entries({
      U016: 'thermal camera', U172: 'doorway sensor', U028: 'non-contact infrared (NCIR) thermometer',
    })) {
      if (text.includes(model)) assert.ok(text.includes('If you have an optional ' + model + ' ' + name), text);
    }
  }
  assert.deepEqual([...seen].sort(), Object.keys(terms).sort());
});

test('The tripod uses a screw. The magnetic sensor is optional.', () => {
  for (const page of [firstHunt[3], guidePages[1]]) {
    assert.match(page, /adult/);
    assert.match(page, /tripod screw/);
    assert.match(page, /three blue feet/);
    assert.match(page, /Live view/);
    assert.doesNotMatch(page, /magnet/i);
  }
  assert.match(guidePages[1], /brass threaded socket on the\s+bottom edge beside the card slot/);
  assert.match(ghostLore[8], /If you have an optional magnetic sensor,/);
  assert.match(ghostLore[8], /Keep it away from magnets\./);
});

test('Both Options lessons show the initial settings and explain how to save changes.', () => {
  const guide = createGuide();
  for (let step = 1; step < 6; step++) guide.move('next');
  const example = guideExample(4);
  assert.ok(guide.render().includes(example));
  const labels = example.replace(/<[^>]+>/g, ' ').replace(/\s+/g, ' ');
  assert.match(labels, /Save motion frames ON Save photos ON Save sound clips ON/);
  for (const lesson of [firstHunt[5], guidePages[4]]) {
    assert.match(lesson, /Ask everyone before you record/);
    assert.match(lesson, /All three options start ON/);
    assert.match(lesson, /Tap Apply to save your choices/);
    assert.match(lesson, /Your choices stay until you change them/);
    assert.doesNotMatch(lesson, /one hunt|restart/i);
  }
});

test('The guide explains the motion clip length and older grid replays.', () => {
  for (const lesson of [firstHunt[9], guidePages[10]]) {
    const text = lesson.replace(/\s+/g, ' ');
    assert.match(text, /up to 2 seconds before motion/);
    assert.match(text, /about 2 seconds without motion or when Capture ends/);
  }
  assert.match(guidePages[10], /Old hunts may have just a grid/);
});

test('First hunt opens before Topics and returns to Home without a Capture action.', () => {
  const guide = createGuide();
  assert.equal(firstHunt.length, 16);
  assert.match(guide.render(), /<h2>First hunt<\/h2>/);
  guide.move('back');
  for (const [index, page] of firstHunt.entries()) {
    const html = guide.render();
    assert.ok(html.includes(`<h3>${page.split('\n')[0]}</h3>`));
    assert.ok(html.includes(`${index + 1} / ${firstHunt.length}`));
    assert.match(html, /<figcaption>/);
    assert.doesNotMatch(html, /data-act=|undefined|NaN/);
    if (index === firstHunt.length - 1) assert.match(html, /Go to Home/);
    assert.equal(guide.move('next'), index < firstHunt.length - 1);
  }
  assert.match(guide.render(), /<span>1 \/ 16<\/span>/);
});

test('The reference topics keep the current first hunt step. Restart returns to step one.', () => {
  const guide = createGuide();
  const start = guide.render();
  guide.move('next');
  const lesson = guide.render();
  guide.move('topics');
  assert.equal(guide.topicsOpen, true);
  assert.equal(guide.render().match(/data-page=/g).length, 24);
  assert.match(guide.render(), /data-tip="hunt"/);
  guide.move('topic', 9);
  assert.match(guide.render(), /<span>10 \/ 24<\/span>/);
  guide.move('next');
  assert.equal(guide.topic, 10);
  guide.move('topics');
  guide.move('hunt');
  assert.equal(guide.render(), lesson);
  guide.move('restart');
  assert.equal(guide.render(), start);
});

test('Ghost lore covers 12 measurements. Done returns to the current First hunt lesson.', () => {
  const guide = createGuide();
  guide.move('next');
  const lesson = guide.render();
  assert.match(lesson, /data-tip="lore"/);
  guide.move('topics');
  assert.match(guide.render(), /data-tip="lore"/);
  guide.move('lore');
  const samples = ['Record 5 s', '102 mg', 'At trigger', 'Brightness', '1 dB', '3137 mW',
    '31.8 C', '36 / 100', '10.4 mG', '20.9 C', '26.7 C', '550 mm'];
  assert.equal(ghostLore.length, samples.length);
  for (const [i, page] of ghostLore.entries()) {
    const html = guide.render();
    assert.match(html, /<h2>Ghost lore<\/h2>/);
    assert.ok(html.includes(`<h3>${page.split('\n')[0]}</h3>`));
    assert.ok(html.includes(samples[i]), samples[i]);
    assert.match(html, /data-tip="hunt"/);
    assert.doesNotMatch(html, /data-act=|undefined|NaN/);
    assert.equal(guide.move('next'), true);
  }
  assert.equal(guide.render(), lesson);
});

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
