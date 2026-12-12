'use strict';

(() => {
  const encode = text => new TextEncoder().encode(text);

  // ZIP, PCM WAV, and BMP all use little-endian fields.
  function buffer(size) {
    const bytes = new Uint8Array(size);
    const view = new DataView(bytes.buffer);
    return {
      bytes,
      u16: (at, value) => view.setUint16(at, value, true),
      u32: (at, value) => view.setUint32(at, value, true),
    };
  }

  const crcTable = Uint32Array.from({ length: 256 }, (_, n) => {
    for (let i = 0; i < 8; i++) n = (n >>> 1) ^ (n & 1 ? 0xedb88320 : 0);
    return n;
  });

  function checksum(data) {
    let crc = 0xffffffff;
    for (let i = 0; i < data.length; i++) crc = (crc >>> 8) ^ crcTable[(crc ^ data[i]) & 255];
    return ~crc >>> 0;
  }

  // Read only the log. Never unpack paths or load media from a file that the user selects.
  async function openLog(file) {
    const limit = 4000000;
    const prefix = await file.slice(0,4).arrayBuffer();
    if (prefix.byteLength !== 4) throw Error('The file is too short.');
    if (new DataView(prefix).getUint32(0,true) !== 0x04034b50) {
      if (file.size > limit) throw Error('The log is too large.');
      return file.text();
    }
    let offset = 0;
    // Our ZIP writer places session.json directly after the short README.
    for (let i=0; i<2; i++) {
      const header = new DataView(await file.slice(offset,offset+30).arrayBuffer());
      const length = header.getUint32(18,true);
      if (header.getUint32(0,true)!==0x04034b50 || header.getUint32(6,true)!==0 ||
          length!==header.getUint32(22,true) || length>limit) break;
      const name = header.getUint16(26,true);
      const extra = header.getUint16(28,true);
      offset += 30;
      const path = await file.slice(offset,offset+name).text();
      offset += name+extra;
      if (path === 'session.json') {
        const bytes = new Uint8Array(await file.slice(offset,offset+length).arrayBuffer());
        if (bytes.length!==length || checksum(bytes)!==header.getUint32(14,true)) break;
        return new TextDecoder().decode(bytes);
      }
      offset += length;
    }
    throw Error('Open the original ZIP file or session.json.');
  }

  function zip(start) {
    const parts = [], directory = [];
    let offset = 0, size = 0, count = 0;

    function add(path, content, date = start) {
      const name = encode(path);
      const data = typeof content === 'string' ? encode(content) : content;
      const crc = checksum(data);

      // ZIP uses local time with two-second resolution. The CSV files keep the full timestamps.
      const year = Math.max(1980, Math.min(2107, date.getUTCFullYear()));
      const local = buffer(30);
      local.u32(0, 0x04034b50);
      local.u16(4, 20);
      local.u16(10, date.getUTCHours() << 11 | date.getUTCMinutes() << 5 | date.getUTCSeconds() >> 1);
      local.u16(12, (year - 1980) << 9 | (date.getUTCMonth() + 1) << 5 | date.getUTCDate());
      local.u32(14, crc);
      local.u32(18, data.length);
      local.u32(22, data.length);
      local.u16(26, name.length);
      // Release each media buffer before the browser assembles the full archive.
      parts.push(new Blob([local.bytes, name, data]));

      const entry = buffer(46);
      entry.u32(0, 0x02014b50);
      entry.u16(4, 20);
      entry.bytes.set(local.bytes.subarray(4), 6);
      entry.u32(42, offset);
      directory.push(entry.bytes, name);
      offset += local.bytes.length + name.length + data.length;
      size += entry.bytes.length + name.length;
      count++;
    }

    function finish() {
      const end = buffer(22);
      end.u32(0, 0x06054b50);
      end.u16(8, count);
      end.u16(10, count);
      end.u32(12, size);
      end.u32(16, offset);
      return new Blob([...parts, ...directory, end.bytes], { type: 'application/zip' });
    }

    return { add, finish };
  }

  function wav(event) {
    const rate = 16000, samples = 5 * rate;
    const file = buffer(44 + 2 * samples);
    file.bytes.set(encode('RIFF'));
    file.u32(4, file.bytes.length - 8);
    file.bytes.set(encode('WAVEfmt '), 8);
    file.u32(16, 16);
    file.u16(20, 1);
    file.u16(22, 1);
    file.u32(24, rate);
    file.u32(28, 2 * rate);
    file.u16(32, 2);
    file.u16(34, 16);
    file.bytes.set(encode('data'), 36);
    file.u32(40, 2 * samples);
    for (let i = 0; i < samples; i++) {
      const sample = Ghost.clipSample(i / rate, event);
      file.u16(44 + 2 * i, Math.round(sample * (sample < 0 ? 32768 : 32767)));
    }
    return file.bytes;
  }

  function bmp(event) {
    const width = 640, height = 360, pixels = 54 + 256 * 4;
    const file = buffer(pixels + width * height);
    file.bytes.set(encode('BM'));
    file.u32(2, file.bytes.length);
    file.u32(10, pixels);
    file.u32(14, 40);
    file.u32(18, width);
    file.u32(22, height);
    file.u16(26, 1);
    file.u16(28, 8);
    file.u32(34, width * height);
    // Each palette entry contains three equal color values and one reserved byte.
    for (let i = 0; i < 256; i++) file.bytes.fill(i, 54 + 4 * i, 57 + 4 * i);
    let at = pixels;
    for (let y = height - 1; y >= 0; y--) {
      for (let x = 0; x < width; x++) file.bytes[at++] = Ghost.framePixel(x, y, event);
    }
    return file.bytes;
  }

  function archive(run) {
    // Use the offset from the session even if the reviewer changes time zones.
    const date = second => new Date(run.start + run.offset * 60000 + second * 1000);
    const minutes = Math.abs(run.offset);
    const two = n => String(n).padStart(2, '0');
    const zone = (run.offset < 0 ? '-' : '+') + two(Math.floor(minutes / 60)) + ':' + two(minutes % 60);
    const timestamp = time => time.toISOString().slice(0, -1) + zone;
    const { add, finish } = zip(date(0));
    add('README.txt', [
      run.camera ? 'GhostTrap local camera log' : 'GhostTrap microSD example',
      run.camera ? 'The camera measured changes in brightness. This log contains no photos, video, or audio.' :
        'GhostTrap simulated all sensor readings, events, audio clips, and images.',
      'Open events.csv to find an event by timestamp. The starred column shows your selections.',
      run.camera ? 'The peak column shows the changed area as a percentage at the trigger.' :
        'The peak column shows the highest PKE score for each event. A vertical bar separates multiple sources.',
      'Use elapsed_s to find the same second in readings.csv. A gap has no sensor values.',
      'Each timestamp includes the UTC offset at the start of the session.',
      'The optional WAV files in clips/ contain five seconds of mono audio at 16 kHz.',
      'The optional BMP files in frames/ show grayscale motion test charts.',
      'Open session.json in the simulator to review the session.',
    ].join('\r\n') + '\r\n');
    add('session.json', JSON.stringify(run));

    const events = ['timestamp,elapsed_s,sources,peak,starred,test,clip,frame,note'];
    run.events.forEach((event, index) => {
      const time = date(event.at);
      const name = time.toISOString().slice(0, 19).replaceAll(':', '-') + '_' + (index + 1);
      const clip = event.clip ? 'clips/' + name + '.wav' : '';
      const frame = event.frame ? 'frames/' + name + '.bmp' : '';
      if (clip) add(clip, wav(event), time);
      if (frame) add(frame, bmp(event), time);
      events.push([timestamp(time), event.at, event.sources.join('|'), event.peak,
        event.saved, event.test, clip, frame, event.note || ''].join(','));
    });
    add('events.csv', events.join('\r\n') + '\r\n');

    const fields = run.camera ? ['motion_percent','brightness_percent'] : ['pke', 'sound_relative_dB', 'vibration_mg', 'motion_percent', 'radio_change_dB',
      'chip_degC', 'power_mW', 'wifi_count', 'ble_count'];
    const port = { magnetic: 'magnetic_mG', thermal: 'thermal_degC', distance: 'distance_m' }[run.port];
    if (port) fields.push('port_a_' + port);
    const readings = ['timestamp,elapsed_s,status,' + fields.join(',')];
    run.rows.forEach((row, second) => {
      const values = row ? row.slice(0, fields.length) : new Array(fields.length);
      readings.push([timestamp(date(second)), second, row ? 'ok' : 'gap', ...values].join(','));
    });
    add('readings.csv', readings.join('\r\n') + '\r\n');
    return finish();
  }

  Object.assign(Ghost, {archive, openLog});
})();
