'use strict';

(() => {
  const encode = text => new TextEncoder().encode(text);
  const decodeText = bytes => new TextDecoder().decode(bytes);

  // ZIP, PCM WAV, BMP, GRD, and GTC2 all use little-endian fields.
  function buffer(size) {
    const bytes = new Uint8Array(size);
    const view = new DataView(bytes.buffer);
    return {
      bytes,
      view,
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

  function crcView(view, length = view.byteLength - 4) {
    let crc = 0xffffffff;
    for (let i = 0; i < length; i++) crc = (crc >>> 8) ^ crcTable[(crc ^ view.getUint8(i)) & 255];
    return ~crc >>> 0;
  }

  function verifyCsvLine(rawLine) {
    const line = rawLine.endsWith('\r') ? rawLine.slice(0, -1) : rawLine;
    if (line.length < 10 || line[line.length - 9] !== ',') return null;
    const body = line.slice(0, -9);
    const hex = line.slice(-8);
    if (!/^[0-9a-f]{8}$/.test(hex)) return null;
    if (checksum(encode(body)) !== parseInt(hex, 16)) return null;
    return body;
  }

  // Read a single log file: session.json, browser export ZIP, or Tab5 LOG.CSV.
  async function openLog(file) {
    const limit = 8000000;
    const prefix = await file.slice(0, 4).arrayBuffer();
    if (prefix.byteLength !== 4) throw Error('The file is too short.');
    if (new DataView(prefix).getUint32(0, true) !== 0x04034b50) {
      if (file.size > limit) throw Error('The log is too large.');
      return file.text();
    }
    let offset = 0;
    // Our ZIP writer places session.json directly after the short README.
    for (let i = 0; i < 4; i++) {
      const slice = await file.slice(offset, offset + 30).arrayBuffer();
      if (slice.byteLength < 30) break;
      const header = new DataView(slice);
      const length = header.getUint32(18, true);
      if (header.getUint32(0, true) !== 0x04034b50 || header.getUint32(6, true) !== 0 ||
          length !== header.getUint32(22, true) || length > limit) break;
      const name = header.getUint16(26, true);
      const extra = header.getUint16(28, true);
      offset += 30;
      const path = await file.slice(offset, offset + name).text();
      offset += name + extra;
      if (path === 'session.json' || /(?:^|\/)LOG\.CSV$/i.test(path)) {
        const bytes = new Uint8Array(await file.slice(offset, offset + length).arrayBuffer());
        if (bytes.length !== length || checksum(bytes) !== header.getUint32(14, true)) break;
        return decodeText(bytes);
      }
      offset += length;
    }
    throw Error('Open the original ZIP file, session.json, or Tab5 LOG.CSV.');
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
    if (event.pcm?.samples?.length) {
      const rate = event.pcm.rate || 16000;
      const samples = event.pcm.samples;
      const file = buffer(44 + 2 * samples.length);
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
      file.u32(40, 2 * samples.length);
      for (let i = 0; i < samples.length; i++) {
        const s = Math.max(-1, Math.min(1, samples[i]));
        file.view.setInt16(44 + 2 * i, Math.round(s * (s < 0 ? 32768 : 32767)), true);
      }
      return file.bytes;
    }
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

  // Write standard 24-bit BGR .BMP (691,254 bytes at 640x360), matching Tab5 firmware.
  function bmp(event) {
    const width = 640, height = 360, header = 54, imageBytes = width * height * 3;
    const file = buffer(header + imageBytes);
    file.bytes.set(encode('BM'));
    file.u32(2, file.bytes.length);
    file.u32(10, header);
    file.u32(14, 40);
    file.u32(18, width);
    file.u32(22, height);
    file.u16(26, 1);
    file.u16(28, 24);
    file.u32(34, imageBytes);
    const rgba = event.bmpImage?.width === width && event.bmpImage?.height === height ? event.bmpImage.rgba : null;
    let at = header;
    for (let y = height - 1; y >= 0; y--) {
      for (let x = 0; x < width; x++) {
        if (rgba) {
          const p = (y * width + x) * 4;
          file.bytes[at++] = rgba[p + 2];
          file.bytes[at++] = rgba[p + 1];
          file.bytes[at++] = rgba[p];
        } else {
          const v = Ghost.framePixel(x, y, event);
          file.bytes[at++] = v;
          file.bytes[at++] = v;
          file.bytes[at++] = v;
        }
      }
    }
    return file.bytes;
  }

  // Write standard 60-step 15 fps Tab5 .GRD (20,292 bytes, CRC32-sealed).
  function encodeGrd(trail) {
    const steps = 60, cells = 336, stepBytes = cells + 2, bodyBytes = steps * stepBytes;
    const file = buffer(bodyBytes + 12);
    let valid = 0n;
    const fast = trail.length === 60;
    for (let i = 0; i < steps; i++) {
      let frame = null;
      if (fast) {
        frame = trail[i];
      } else {
        const pos = 7 + (i - 30) * 4 / 15;
        const j = Math.round(pos);
        if (j >= 0 && j < trail.length) frame = trail[j];
      }
      if (!frame) continue;
      valid |= (1n << BigInt(i));
      const offset = i * stepBytes;
      for (let c = 0; c < cells; c++) file.bytes[offset + c] = frame[2 + c] || 0;
      file.bytes[offset + cells] = Math.min(100, Math.max(0, frame[0] || 0));
      file.bytes[offset + cells + 1] = Math.min(100, Math.max(0, frame[1] || 0));
    }
    if (!valid) {
      valid = 1n << 30n;
    }
    file.view.setBigUint64(bodyBytes, valid, true);
    file.u32(bodyBytes + 8, checksum(file.bytes.subarray(0, bodyBytes + 8)));
    return file.bytes;
  }

  function decodeGrd(arrayBuffer) {
    const cells = 336, stepBytes = cells + 2;
    const legacy = arrayBuffer.byteLength === 15 * stepBytes + 6;
    const current = arrayBuffer.byteLength === 60 * stepBytes + 12;
    if (!legacy && !current) throw Error('Invalid .GRD file size.');
    const steps = legacy ? 15 : 60;
    const bodyBytes = steps * stepBytes;
    const view = new DataView(arrayBuffer);
    const sum = crcView(view);
    if (sum !== view.getUint32(arrayBuffer.byteLength - 4, true)) throw Error('The .GRD checksum failed.');
    const valid = legacy ? BigInt(view.getUint16(bodyBytes, true)) : view.getBigUint64(bodyBytes, true);
    if (!valid || (valid >> BigInt(steps))) throw Error('The .GRD frame mask is invalid.');
    const trail = Array.from({ length: steps }, (_, i) => {
      const offset = i * stepBytes;
      const level = view.getUint8(offset + cells);
      const light = view.getUint8(offset + cells + 1);
      if (level > 100 || light > 100) throw Error('The .GRD readings are out of range.');
      if (!(valid & (1n << BigInt(i)))) return null;
      const data = new Array(cells);
      for (let c = 0; c < cells; c++) data[c] = view.getUint8(offset + c);
      return [level, light, ...data];
    });
    return {
      steps,
      fps: legacy ? 4 : 15,
      trigger: legacy ? 7 : 30,
      valid,
      gridCRC: sum,
      trail,
    };
  }

  function decodeBmp(arrayBuffer) {
    const view = new DataView(arrayBuffer);
    if (view.byteLength < 54 || view.getUint8(0) !== 0x42 || view.getUint8(1) !== 0x4d)
      throw Error('Invalid BMP header.');
    const dataOffset = view.getUint32(10, true);
    const headerSize = view.getUint32(14, true);
    if (headerSize < 40) throw Error('Unsupported BMP header.');
    const width = view.getInt32(18, true);
    const rawHeight = view.getInt32(22, true);
    const topDown = rawHeight < 0;
    const height = Math.abs(rawHeight);
    const bits = view.getUint16(28, true);
    const compression = view.getUint32(30, true);
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096 || compression !== 0)
      throw Error('Unsupported BMP dimensions or compression.');
    if (![8, 24, 32].includes(bits)) throw Error('Unsupported BMP bit depth.');
    const stride = Math.floor((width * bits + 31) / 32) * 4;
    if (dataOffset + stride * height > view.byteLength) throw Error('Truncated BMP pixel data.');
    const rgba = new Uint8ClampedArray(width * height * 4);
    const paletteOffset = 14 + headerSize;
    for (let row = 0; row < height; row++) {
      const y = topDown ? row : height - 1 - row;
      const srcRow = dataOffset + row * stride;
      for (let x = 0; x < width; x++) {
        const dst = (y * width + x) * 4;
        if (bits === 24 || bits === 32) {
          const p = srcRow + x * (bits >> 3);
          rgba[dst] = view.getUint8(p + 2);
          rgba[dst + 1] = view.getUint8(p + 1);
          rgba[dst + 2] = view.getUint8(p);
          rgba[dst + 3] = 255;
        } else {
          const idx = view.getUint8(srcRow + x);
          const pal = paletteOffset + idx * 4;
          rgba[dst] = view.getUint8(pal + 2);
          rgba[dst + 1] = view.getUint8(pal + 1);
          rgba[dst + 2] = view.getUint8(pal);
          rgba[dst + 3] = 255;
        }
      }
    }
    return { width, height, rgba };
  }

  function decodeWav(arrayBuffer) {
    const view = new DataView(arrayBuffer);
    if (view.byteLength < 44 || view.getUint32(0, false) !== 0x52494646 || view.getUint32(8, false) !== 0x57415645)
      throw Error('Invalid WAV header.');
    let offset = 12, channels = 1, rate = 16000, bits = 16, format = 1, dataStart = -1, dataBytes = 0;
    while (offset + 8 <= view.byteLength) {
      const id = view.getUint32(offset, false);
      const size = view.getUint32(offset + 4, true);
      const body = offset + 8;
      if (id === 0x666d7420 && size >= 16 && body + size <= view.byteLength) {
        format = view.getUint16(body, true);
        channels = view.getUint16(body + 2, true);
        rate = view.getUint32(body + 4, true);
        bits = view.getUint16(body + 14, true);
      } else if (id === 0x64617461) {
        dataStart = body;
        dataBytes = Math.min(size, view.byteLength - body);
        break;
      }
      offset = body + size + (size & 1);
    }
    if (format !== 1 || dataStart < 0 || channels < 1 || channels > 2 || ![8, 16].includes(bits) || rate < 4000 || rate > 96000)
      throw Error('Unsupported WAV audio format.');
    const bytesPerFrame = channels * (bits >> 3);
    const frameCount = Math.floor(dataBytes / bytesPerFrame);
    const samples = new Float32Array(frameCount);
    for (let i = 0; i < frameCount; i++) {
      let sum = 0;
      for (let ch = 0; ch < channels; ch++) {
        const at = dataStart + i * bytesPerFrame + ch * (bits >> 3);
        sum += bits === 16 ? view.getInt16(at, true) / 32768 : (view.getUint8(at) - 128) / 128;
      }
      samples[i] = sum / channels;
    }
    return { rate, samples, duration: frameCount / rate };
  }

  // Open Tab5 RGB1 or multi-part GTC2 motion video clips for streaming playback in Review.
  async function openTab5Clip(files, grdTrail = null) {
    const clipWidth = 160, clipHeight = 90, frameBytes = clipWidth * clipHeight * 2;
    const headerSize = 512, recordSize = 29184, partSteps = 54000, maxParts = 9;
    const rgb = files.find(f => /\.RGB$/i.test(f.name));
    if (!rgb) return null;
    const headBuf = await rgb.slice(0, headerSize).arrayBuffer();
    if (headBuf.byteLength < 36) return null;
    const magic = new DataView(headBuf).getUint32(0, false);

    const clipFps = magic === 0x52474231 ? 15 : new DataView(headBuf).getUint16(20, true);
    if (magic === 0x52474231) {
      // RGB1 4-second 60-step recording.
      const full = await rgb.arrayBuffer();
      const view = new DataView(full);
      if (crcView(view) !== view.getUint32(full.byteLength - 4, true)) throw Error('The RGB1 checksum failed.');
      const valid = view.getBigUint64(24, true);
      if (!valid || (valid >> 60n)) throw Error('Invalid RGB1 frame mask.');
      const frames = [];
      let count = 0, lastImage = null;
      for (let i = 0; i < 60; i++) {
        const ms = Math.round((i - 30) * 1000 / clipFps);
        const hasImage = Boolean(valid & (1n << BigInt(i)));
        let image = lastImage;
        if (hasImage) {
          const byteOffset = 32 + count++ * frameBytes;
          image = new Uint16Array(clipWidth * clipHeight);
          for (let p = 0; p < image.length; p++) image[p] = view.getUint16(byteOffset + p * 2, true);
          lastImage = image;
        }
        const g = grdTrail?.[i];
        const reading = g ? { level: g[0], light: g[1], cells: g.slice(2) } : { level: 0, light: 0, cells: new Array(336).fill(0) };
        if (image || g) frames.push({ ms, image, reading, held: !hasImage && Boolean(image) });
      }
      return { kind: 'rgb1', frames };
    }

    if (magic !== 0x47544332) return null;

    const base = rgb.name.slice(0, -1).toUpperCase();
    const parts = [rgb];
    for (const item of files) {
      if (item === rgb || !/\.RG[1-8]$/i.test(item.name)) continue;
      const p = Number(item.name.slice(-1));
      if (item.name.slice(0, -1).toUpperCase() === base && p >= 1 && p < maxParts && !parts[p]) parts[p] = item;
    }

    function checkPartHeader(buf, file, p) {
      const v = new DataView(buf);
      if (v.byteLength !== headerSize || v.getUint32(0, false) !== 0x47544332) throw Error('Invalid GTC2 header.');
      if (crcView(v) !== v.getUint32(headerSize - 4, true)) throw Error('GTC2 header checksum failed.');
      const trig = v.getUint16(22, true);
      if (v.getUint16(16, true) !== clipWidth || v.getUint16(18, true) !== clipHeight ||
          v.getUint16(20, true) !== clipFps || ![15, 30].includes(clipFps) || trig > 2 * clipFps || v.getUint32(24, true) !== p * partSteps)
        throw Error('Unsupported GTC2 header metadata.');
      const body = file.size - headerSize;
      if (body < recordSize || body > recordSize * partSteps) throw Error('Invalid GTC2 part size.');
      return {
        session: v.getUint32(4, true),
        second: v.getUint32(8, true),
        gridCRC: v.getUint32(12, true),
        trigger: trig,
        steps: Math.floor(body / recordSize),
      };
    }

    const firstInfo = checkPartHeader(headBuf, rgb, 0);
    let totalSteps = firstInfo.steps;
    const validParts = [rgb];
    for (let p = 1; p < parts.length; p++) {
      if (!parts[p] || totalSteps !== p * partSteps) break;
      try {
        const info = checkPartHeader(await parts[p].slice(0, headerSize).arrayBuffer(), parts[p], p);
        if (info.session !== firstInfo.session || info.second !== firstInfo.second ||
            info.trigger !== firstInfo.trigger || info.gridCRC !== firstInfo.gridCRC) break;
        validParts.push(parts[p]);
        totalSteps += info.steps;
      } catch { break; }
    }

    // Build lightweight step descriptors for Review scrubber; stream actual pixels via File.slice() cache.
    const cache = new Map();
    const hydratedSecs = new Set();
    const maxSecWindow = 2;
    const totalSecs = Math.ceil(totalSteps / clipFps);
    let lastHeld = null;
    let prefetching = false;

    function unpackPixels(buf, byteOffset) {
      const v = new DataView(buf, byteOffset, frameBytes);
      const out = new Uint16Array(clipWidth * clipHeight);
      for (let i = 0; i < out.length; i++) out[i] = v.getUint16(i * 2, true);
      return out;
    }

    async function loadSecond(sec) {
      const first = sec * clipFps, n = Math.min(clipFps, totalSteps - first);
      const partFile = validParts[Math.floor(first / partSteps)];
      const offset = headerSize + (first % partSteps) * recordSize;
      const buf = await partFile.slice(offset, offset + n * recordSize).arrayBuffer();
      if (buf.byteLength !== n * recordSize) throw Error('GTC2 slice read short.');
      return Array.from({ length: n }, (_, i) => {
        const at = i * recordSize;
        const stepIndex = first + i;
        const v = new DataView(buf, at, recordSize);
        const flags = v.getUint32(4, true);
        if (crcView(v) !== v.getUint32(recordSize - 4, true) || v.getUint32(0, true) !== stepIndex || flags > 3) {
          return { step: stepIndex, error: true, image: null, reading: null };
        }
        const level = v.getUint8(344), light = v.getUint8(345);
        if ((flags & 2) && (level > 100 || light > 100)) {
          return { step: stepIndex, error: true, image: null, reading: null };
        }
        const cells = flags & 2 ? Array.from(new Uint8Array(buf, at + 8, 336)) : null;
        return {
          step: stepIndex,
          error: false,
          image: flags & 1 ? unpackPixels(buf, at + 380) : null,
          reading: flags & 2 ? { level, light, cells } : null,
        };
      });
    }

    function block(sec) {
      if (!cache.has(sec)) {
        const p = loadSecond(sec).catch(err => {
          if (cache.get(sec) === p) cache.delete(sec);
          throw err;
        });
        cache.set(sec, p);
      }
      return cache.get(sec);
    }

    const emptyReading = { level: 0, light: 0, cells: new Array(336).fill(0) };
    const streamFrames = Array.from({ length: totalSteps }, (_, i) => ({
      ms: Math.round((i - firstInfo.trigger) * 1000 / clipFps),
      step: i,
      image: null,
      reading: emptyReading,
      streamed: true,
      hydrated: false,
    }));

    function evictSecond(s) {
      cache.delete(s);
      if (!hydratedSecs.has(s)) return;
      hydratedSecs.delete(s);
      const start = s * clipFps, end = Math.min(totalSteps, start + clipFps);
      for (let idx = start; idx < end; idx++) {
        streamFrames[idx].image = null;
        streamFrames[idx].hydrated = false;
      }
    }

    function trim(sec) {
      for (const k of [...cache.keys()]) if (Math.abs(k - sec) > maxSecWindow) evictSecond(k);
      for (const s of [...hydratedSecs]) if (Math.abs(s - sec) > maxSecWindow) evictSecond(s);
    }

    function composeTrailReading(history, upto) {
      const item = history[upto];
      if (!item?.reading) return emptyReading;
      const cells = item.reading.cells.slice();
      const spanSteps = Math.ceil(clipFps * 0.75);
      for (let age = 1; age <= spanSteps && age <= upto; age++) {
        const earlier = history[upto - age]?.reading;
        if (!earlier) continue;
        const fade = Math.round(256 * (1 - age / (spanSteps + 1)));
        for (let c = 0; c < 336; c++) {
          const decayed = (earlier.cells[c] * fade) >> 8;
          if (decayed > cells[c]) cells[c] = decayed;
        }
      }
      return { level: item.reading.level, light: item.reading.light, cells };
    }

    async function findOlderHeld(beforeSec) {
      for (let s = beforeSec; s >= 0; s--) {
        const chunk = await block(s);
        for (let i = chunk.length - 1; i >= 0; i--) {
          if (chunk[i].error) return null;
          if (chunk[i].image) {
            const prevChunk = i < Math.ceil(clipFps * 0.75) && s > 0 ? await block(s - 1) : [];
            const combined = prevChunk.concat(chunk.slice(0, i + 1));
            const heldReading = composeTrailReading(combined, combined.length - 1);
            return { step: chunk[i].step, image: chunk[i].image, reading: heldReading };
          }
        }
      }
      return null;
    }

    async function hydrateSecond(sec, allowPrefetch = true) {
      const [past, curr] = await Promise.all([sec ? block(sec - 1) : [], block(sec)]);
      const combined = past.concat(curr);
      let olderResolved = false;
      let olderHeld = null;

      for (let i = 0; i < curr.length; i++) {
        const upto = past.length + i;
        const cur = curr[i];
        const stepIdx = cur.step;
        let image = cur.image;
        let reading = composeTrailReading(combined, upto);
        let heldFrom = null;

        if (image) {
          lastHeld = { step: stepIdx, verifiedUntil: stepIdx, image, reading };
        } else if (!cur.error) {
          let found = -1;
          for (let j = upto - 1; j >= 0; j--) {
            if (combined[j].error) { found = -2; break; }
            if (combined[j].image) { found = j; break; }
          }
          if (found >= 0) {
            image = combined[found].image;
            const heldReading = composeTrailReading(combined, found);
            reading = cur.reading ? { level: cur.reading.level, light: cur.reading.light, cells: heldReading.cells } : heldReading;
            heldFrom = combined[found].step;
            lastHeld = { step: heldFrom, verifiedUntil: stepIdx, image, reading: heldReading };
          } else if (found !== -2) {
            if (lastHeld && lastHeld.step < combined[0].step && lastHeld.verifiedUntil >= combined[0].step - 1) {
              lastHeld.verifiedUntil = Math.max(lastHeld.verifiedUntil, stepIdx);
              image = lastHeld.image;
              reading = cur.reading ? { level: cur.reading.level, light: cur.reading.light, cells: lastHeld.reading.cells } : lastHeld.reading;
              heldFrom = lastHeld.step;
            } else {
              if (!olderResolved) {
                olderResolved = true;
                olderHeld = await findOlderHeld(sec - 2);
              }
              if (olderHeld) {
                image = olderHeld.image;
                heldFrom = olderHeld.step;
                reading = cur.reading ? { level: cur.reading.level, light: cur.reading.light, cells: olderHeld.reading.cells } : olderHeld.reading;
                lastHeld = { step: heldFrom, verifiedUntil: stepIdx, image, reading: olderHeld.reading };
              }
            }
          }
        } else {
          image = null;
          reading = emptyReading;
        }

        const slot = streamFrames[stepIdx];
        slot.image = image;
        slot.reading = reading;
        slot.heldFrom = heldFrom;
        slot.hydrated = true;
      }

      hydratedSecs.add(sec);
      trim(sec);

      if (allowPrefetch && sec + 1 < totalSecs && !hydratedSecs.has(sec + 1) && !prefetching) {
        prefetching = true;
        hydrateSecond(sec + 1, false).catch(() => {}).finally(() => { prefetching = false; });
      }
    }

    async function readStep(index) {
      const clamped = Math.max(0, Math.min(totalSteps - 1, index));
      const sec = Math.floor(clamped / clipFps);
      trim(sec);
      if (!streamFrames[clamped].hydrated) {
        await hydrateSecond(sec, true);
      } else if (sec + 1 < totalSecs && !hydratedSecs.has(sec + 1) && !prefetching) {
        prefetching = true;
        hydrateSecond(sec + 1, false).catch(() => {}).finally(() => { prefetching = false; });
      }
      return streamFrames[clamped];
    }

    // Warm both the start of the clip (step 0) and the trigger second so Motion Replay and thumbnails render immediately.
    await hydrateSecond(0, false);
    const trigSec = Math.floor(Math.min(firstInfo.trigger, totalSteps - 1) / clipFps);
    for (let s = 1; s <= trigSec; s++) await hydrateSecond(s, false);
    return { kind: 'gtc2', fps: clipFps, trigger: firstInfo.trigger, steps: totalSteps, frames: streamFrames, readStep, hydratedSecs };
  }

  const baseCsvCols = 'elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,';
  const portCsv21 = 'cool_C10,warm_C10,spot_C10,distance_mm,crc32';
  const portCsv22 = 'cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32';

  const tab5BitNames = [
    [1, 'Sound', 'sound'],
    [2, 'Vibration', 'vibration'],
    [4, 'Motion', 'motion'],
    [8, 'Wi-Fi', 'radio'],
    [16, 'Bluetooth', 'radio'],
    [32, 'Thermal camera', 'port'],
    [64, 'Spot thermometer', 'port'],
    [128, 'Doorway tripwire', 'port'],
    [256, 'EMF meter', 'port'],
  ];

  function decodeTab5Sources(mask) {
    const labels = [];
    const ids = [];
    for (const [bit, label, id] of tab5BitNames) {
      if (!(mask & bit)) continue;
      labels.push(label);
      if (!ids.includes(id)) ids.push(id);
    }
    return { labels, ids };
  }

  function parseTab5Timestamp(stamp) {
    if (!stamp || stamp === '-') {
      return { start: Date.UTC(2026, 0, 1, 0, 0, 0), offset: 0, clockUnavailable: true };
    }
    const m = stamp.match(/^(\d{4})-(\d{2})-(\d{2}) (\d{2}):(\d{2}):(\d{2})$/);
    if (!m) return { start: Date.UTC(2026, 0, 1, 0, 0, 0), offset: 0, clockUnavailable: true };
    const utcMs = Date.UTC(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6]);
    return { start: utcMs, offset: 0, clockUnavailable: false };
  }

  function parseTab5Log(text, options = {}) {
    const lines = String(text).split('\n');
    if (lines.at(-1) === '') lines.pop();
    if (lines.length < 2) throw Error('The Tab5 LOG.CSV header is incomplete.');
    const head = verifyCsvLine(lines[0]);
    if (!head) throw Error('The Tab5 LOG.CSV header checksum failed.');
    const match = head.match(/^GT([1-4]),(\d+),(\d+),([0-9: -]{19}|-)(?:,(-?\d+),(-?\d+),(-?\d+),(-?\d+),(-?\d+))?$/);
    if (!match) throw Error('Not a valid GhostTrap GT1 through GT4 LOG.CSV file.');
    const version = Number(match[1]);
    const tab5Id = Number(match[2]);
    const rawDuration = Number(match[3]);
    if (!tab5Id || (options.expectedId && tab5Id !== options.expectedId) || rawDuration > 28800)
      throw Error('Invalid Tab5 session header.');

    const colLine = lines[1].endsWith('\r') ? lines[1].slice(0, -1) : lines[1];
    let colCount = 0;
    if (version < 3 && colLine === baseCsvCols + 'crc32') colCount = 16;
    else if (version >= 3 && colLine === baseCsvCols + portCsv21) colCount = 20;
    else if (version >= 3 && colLine === baseCsvCols + portCsv22) colCount = 21;
    else if (version === 4 && colLine === baseCsvCols + portCsv22.replace('crc32', 'ambient_C10,rh10,imu_C10,mV,mA,mW,battery_pct,charging,ax_mg,ay_mg,az_mg,gx_dps10,gy_dps10,gz_dps10,pitch10,roll10,yaw10,mx_uT10,my_uT10,mz_uT10,wifi_rssi,ble_rssi,balance_pct,rise_dB10,tone_Hz,audio_lead_ms,crc32')) colCount = 47;
    else throw Error('Unsupported Tab5 LOG.CSV columns.');

    const hasPort = colCount >= 20;
    const hasEmf = colCount >= 21;
    const maxAvail = hasEmf ? 511 : hasPort ? 255 : 31;
    const stars = typeof options.stars?.has === 'function' ? options.stars : new Set();

    const rows = [];
    const tab5Rows = [];
    const events = [];
    let elapsed = 0, lastCount = 0, interrupted = true;
    let portKind = 'none';

    for (let idx = 2; idx < lines.length; idx++) {
      const clean = lines[idx].endsWith('\r') ? lines[idx].slice(0, -1) : lines[idx];
      if (clean === 'END') {
        interrupted = Boolean(options.recovery) || idx !== lines.length - 1;
        break;
      }
      const body = verifyCsvLine(lines[idx]);
      if (!body) break;
      const parts = body.split(',');
      if (parts.length !== colCount || parts.some(p => !/^-?\d+$/.test(p))) break;
      const v = parts.map(Number);
      if (v[0] !== elapsed || v[0] >= 28800 || v[1] < 0 || v[1] > maxAvail || (v[2] & ~v[1]) ||
          v[3] > 1000 || v[4] > 10000 || v[5] > 100 || v[6] > 100 || v[7] > 128 || v[8] > 128 ||
          v[9] > 16 || v[10] > 16 || v[11] > 100 || v[12] > 1 || v[13] > 1 || v[14] > 1 ||
          v[15] !== lastCount + (v[2] ? 1 : 0)) break;
      if (hasPort) {
        if (v[16] < -400 || v[16] > v[17] || v[17] > 3000 || v[18] < -700 || v[18] > 3800 ||
            (!(v[1] & 32) && (v[16] || v[17])) || (!(v[1] & 64) && v[18]) ||
            ((v[1] & 128) ? (v[19] < 30 || v[19] > 4000) : v[19] !== 0)) break;
      }
      if (colCount === 47 && v.slice(21).some(n => n < -32768 || n > 32767)) break;
      if (hasEmf && ((v[1] & 256) ? (v[20] < 0 || v[20] > 50000) : v[20] !== 0)) break;

      const avail = v[1];
      const srcMask = v[2];
      const db = Math.round(v[3]) / 10;
      const mg = v[4];
      const motion = v[5];
      const light = v[6];
      const wifiDelta = v[7];
      const bleDelta = v[8];
      const wifiCount = v[9];
      const bleCount = v[10];
      const peak = v[11];
      const coolC = hasPort ? v[16] / 10 : 0;
      const warmC = hasPort ? v[17] / 10 : 0;
      const spotC = hasPort ? v[18] / 10 : 0;
      const distanceMm = hasPort ? v[19] : 0;
      const emfMg = hasEmf ? v[20] : 0;

      if (avail & 256) portKind = 'magnetic';
      else if ((avail & 32) || (avail & 64)) portKind = 'thermal';
      else if (avail & 128) portKind = 'distance';

      const portValue = (avail & 256) ? emfMg : (avail & 128) ? Number((distanceMm / 1000).toFixed(3)) :
        (avail & 64) ? spotC : (avail & 32) ? coolC : 0;

      tab5Rows.push({
        available: avail, sourcesMask: srcMask, db, mg, motion, light,
        wifiDelta, bleDelta, wifiCount, bleCount, peak,
        grid: v[12] === 1, bmp: v[13] === 1, wav: v[14] === 1,
        coolC, warmC, spotC, distanceMm, emfMg,
        measurements: colCount === 47 ? v.slice(21).map(n => n === -32768 ? null : n) : null,
      });

      rows.push(avail ? [
        peak, db, mg, motion, Math.max(wifiDelta, bleDelta),
        (avail & 64) ? spotC : (avail & 32) ? warmC : 0,
        0, wifiCount, bleCount, portValue,
      ] : null);

      if (srcMask) {
        const decoded = decodeTab5Sources(srcMask);
        events.push({
          at: v[0],
          sources: decoded.ids,
          tab5Labels: decoded.labels,
          sourcesMask: srcMask,
          peak,
          saved: stars.has(v[0]),
          test: false,
          clip: v[14] === 1,
          frame: v[13] === 1,
          hasGrid: v[12] === 1,
        });
      }

      elapsed = v[0] + 1;
      lastCount = v[15];
    }

    const ts = parseTab5Timestamp(match[4]);
    const alignedDuration = rawDuration ? Math.ceil(rawDuration / 60) * 60 : 0;
    return {
      id: ts.start + tab5Id,
      tab5: true,
      tab5Id,
      version,
      part: 1,
      start: ts.start,
      startText: match[4] === '-' ? '' : match[4],
      clockUnavailable: ts.clockUnavailable,
      offset: ts.offset,
      duration: alignedDuration,
      rawDuration,
      elapsed,
      status: interrupted ? 'interrupted' : 'complete',
      demo: false,
      audio: events.some(e => e.clip),
      frames: events.some(e => e.frame),
      port: portKind,
      rows,
      tab5Rows,
      events,
    };
  }

  function parseStars(text) {
    const set = new Set();
    for (const line of String(text).split(/\r?\n/)) {
      const trimmed = line.trim();
      if (/^\d+$/.test(trimmed)) set.add(Number(trimmed));
    }
    return set;
  }

  function formatTab5SessionId(id, fallback = '') {
    if (Number.isInteger(id) && id > 0) return String(id).padStart(8, '0');
    return fallback || 'unknown';
  }

  function looksLikeTab5LogText(text) {
    return /^GT[1-4](?:,|[^A-Za-z0-9]|$)/.test(String(text || ''));
  }

  function extractTab5SessionIdFromText(text) {
    const m = String(text || '').match(/^GT[1-4],(\d+)/);
    if (!m) return 0;
    const n = Number(m[1]);
    return Number.isSafeInteger(n) && n > 0 ? n : 0;
  }

  function formatTab5ImportSummary(bundle) {
    const damaged = bundle?.damagedSessions || [];
    const recovered = bundle?.recoveredSessions || [];
    const parts = [];
    if (damaged.length) {
      const ids = damaged.map(d => d.session).join(', ');
      parts.push(
        (damaged.length === 1 ? 'Damaged GhostTrap session ' : 'Damaged GhostTrap sessions ') +
        ids + ' could not be imported'
      );
    }
    if (recovered.length) {
      const ids = recovered.map(r => r.session).join(', ');
      parts.push(
        (recovered.length === 1 ? 'Recovered session ' : 'Recovered sessions ') +
        ids + ' from LOG.BAK'
      );
    }
    return parts.length ? parts.join('. ') + '.' : '';
  }

  async function openTab5Folder(fileList) {
    const entries = Array.from(fileList).map(file => ({
      file,
      path: String(file.webkitRelativePath || file.name).replaceAll('\\', '/'),
    }));
    const byUpper = new Map();
    for (const entry of entries) byUpper.set(entry.path.toUpperCase(), entry.file);

    // Collect root-level (or non-GT) EVP_*.WAV and EVID_*.BMP files if present on the SD card.
    const rootEvp = entries
      .filter(e => /(?:^|\/)EVP_[^/]+\.WAV$/i.test(e.path))
      .sort((a, b) => b.path.localeCompare(a.path))
      .map(e => ({ name: e.path.split('/').pop(), path: e.path, file: e.file }));
    const rootEvid = entries
      .filter(e => /(?:^|\/)EVID_[^/]+\.BMP$/i.test(e.path))
      .sort((a, b) => b.path.localeCompare(a.path))
      .map(e => ({ name: e.path.split('/').pop(), path: e.path, file: e.file }));

    const dirGroups = new Map();
    const ensureGroup = dir => {
      const dirKey = dir.toUpperCase();
      let group = dirGroups.get(dirKey);
      if (!group) {
        const gtMatch = dir.match(/(?:^|\/)GT\/(\d{8})$/i);
        const numMatch = dir.match(/(?:^|\/)(\d{8})$/);
        const dirIdStr = gtMatch ? gtMatch[1] : numMatch ? numMatch[1] : '';
        const expectedId = dirIdStr ? Number(dirIdStr) : 0;
        group = {
          dir,
          dirKey,
          dirIdStr,
          expectedId,
          isGtDir: Boolean(gtMatch || (numMatch && expectedId > 0)),
          csvEntry: null,
          bakEntry: null,
        };
        dirGroups.set(dirKey, group);
      }
      return group;
    };

    for (const entry of entries) {
      const logMatch = entry.path.match(/^(?:(.*)\/)?(LOG\.(CSV|BAK))$/i);
      if (logMatch) {
        const dir = logMatch[1] || '';
        const ext = logMatch[3].toUpperCase();
        const group = ensureGroup(dir);
        if (ext === 'CSV' && !group.csvEntry) group.csvEntry = entry;
        else if (ext === 'BAK' && !group.bakEntry) group.bakEntry = entry;
        continue;
      }
      const gtDirMatch = entry.path.match(/^((?:.*\/)?GT\/\d{8})\//i);
      if (gtDirMatch) ensureGroup(gtDirMatch[1]);
    }

    const readTextSafe = async entry => {
      if (!entry) return { ok: false, text: '', error: null };
      try {
        return { ok: true, text: await entry.file.text(), error: null };
      } catch (err) {
        return { ok: false, text: '', error: err instanceof Error ? err : Error(String(err || 'Could not read file.')) };
      }
    };

    const sessions = [];
    const damagedSessions = [];
    const recoveredSessions = [];

    for (const group of dirGroups.values()) {
      const { dir, dirKey, dirIdStr, expectedId, isGtDir, csvEntry, bakEntry } = group;
      const csvRead = await readTextSafe(csvEntry);
      const bakRead = await readTextSafe(bakEntry);

      const contentIsGt =
        (csvRead.ok && looksLikeTab5LogText(csvRead.text)) ||
        (bakRead.ok && looksLikeTab5LogText(bakRead.text));

      if (!isGtDir && !contentIsGt) {
        // Ignore truly unrelated LOG.CSV / LOG.BAK files when user selects a wider directory.
        continue;
      }

      const prefix = dirKey ? dirKey + '/' : '';
      const starsTxt = byUpper.get(prefix + 'STARS.TXT');
      const starsBak = byUpper.get(prefix + 'STARS.BAK');
      let stars = new Set();
      try {
        if (starsTxt && starsTxt.size > 0) stars = parseStars(await starsTxt.text());
        else if (starsBak && starsBak.size > 0) stars = parseStars(await starsBak.text());
        else if (starsTxt) stars = parseStars(await starsTxt.text());
      } catch {
        try {
          if (starsBak && starsBak.size > 0) stars = parseStars(await starsBak.text());
        } catch { /* Ignore unreadable STARS file so the session log still opens. */ }
      }

      let run = null;
      let csvError = null;
      let bakError = null;
      let usedBackup = false;

      if (csvEntry) {
        if (!csvRead.ok) {
          csvError = csvRead.error;
        } else {
          try {
            run = parseTab5Log(csvRead.text, { expectedId, stars, recovery: false });
          } catch (err) {
            csvError = err instanceof Error ? err : Error(String(err || 'Unreadable LOG.CSV.'));
          }
        }
      }

      if (!run && bakEntry) {
        if (!bakRead.ok) {
          bakError = bakRead.error;
        } else {
          try {
            run = parseTab5Log(bakRead.text, { expectedId, stars, recovery: true });
            usedBackup = true;
          } catch (err) {
            bakError = err instanceof Error ? err : Error(String(err || 'Unreadable LOG.BAK.'));
          }
        }
      }

      const inferredId = run?.tab5Id || expectedId ||
        extractTab5SessionIdFromText(csvRead.text) ||
        extractTab5SessionIdFromText(bakRead.text);
      const sessionLabel = dirIdStr || formatTab5SessionId(inferredId, dir || csvEntry?.file.name || bakEntry?.file.name);

      if (!run) {
        let reason;
        if (!csvEntry && !bakEntry) reason = 'Missing LOG.CSV and LOG.BAK.';
        else if (csvError && bakError) reason = `LOG.CSV: ${csvError.message} LOG.BAK: ${bakError.message}`;
        else if (csvError) reason = csvError.message;
        else if (bakError) reason = `LOG.BAK: ${bakError.message}`;
        else reason = 'Unreadable session log.';
        damagedSessions.push({
          session: sessionLabel,
          tab5Id: inferredId,
          dir,
          path: (csvEntry || bakEntry)?.path || dir,
          reason,
        });
        continue;
      }

      if (usedBackup) {
        const reason = csvEntry
          ? `LOG.CSV was unreadable (${csvError?.message || 'damaged'}); recovered from LOG.BAK.`
          : 'LOG.CSV was missing; recovered from LOG.BAK.';
        run.recovery = true;
        run.recoveredFromBackup = true;
        run.recoveryReason = reason;
        recoveredSessions.push({
          session: formatTab5SessionId(run.tab5Id || inferredId, sessionLabel),
          tab5Id: run.tab5Id || inferredId,
          dir,
          path: bakEntry.path,
          reason,
        });
      } else {
        run.recovery = false;
        run.recoveredFromBackup = false;
      }

      const locate = (at, ext) => {
        const stem = String(at).padStart(5, '0') + '.' + ext.toUpperCase();
        const minDir = 'M' + String(Math.floor(at / 600)).padStart(2, '0');
        return byUpper.get(prefix + minDir + '/' + stem) || byUpper.get(prefix + stem) || null;
      };

      for (const event of run.events) {
        const bmpFile = locate(event.at, 'BMP');
        const wavFile = locate(event.at, 'WAV');
        const grdFile = locate(event.at, 'GRD');
        const rgbFile = locate(event.at, 'RGB');
        const rgbFiles = [];
        if (rgbFile) {
          rgbFiles.push(rgbFile);
          for (let p = 1; p <= 8; p++) {
            const partFile = locate(event.at, 'RG' + p);
            if (!partFile) break;
            rgbFiles.push(partFile);
          }
        }

        event.bmpFile = bmpFile;
        event.wavFile = wavFile;
        event.grdFile = grdFile;
        event.rgbFiles = rgbFiles;
        event.frame = Boolean(bmpFile);
        event.clip = Boolean(wavFile);

        if (grdFile) {
          try {
            const parsedGrd = decodeGrd(await grdFile.arrayBuffer());
            event.trail = parsedGrd.trail;
          } catch { /* Damaged .GRD leaves readings accessible */ }
        }
        if (rgbFiles.length) {
          try {
            const clip = await openTab5Clip(rgbFiles, event.trail || null);
            if (clip?.kind === 'rgb1') {
              Ghost.setMotionFrames?.(event, clip.frames);
              if (!event.trail) {
                event.trail = Array.from({ length: 60 }, (_, i) => [0, 0, ...new Array(336).fill(0)]);
              }
            } else if (clip?.kind === 'gtc2') {
              event.gtc2 = clip;
              event.streamFrames = clip.frames;
            }
          } catch { /* Damaged .RGB falls back to .GRD */ }
        }
      }
      run.audio = run.events.some(e => e.clip);
      run.frames = run.events.some(e => e.frame);
      sessions.push(run);
    }

    sessions.sort((a, b) => (b.tab5Id || b.id) - (a.tab5Id || a.id));
    damagedSessions.sort((a, b) => (b.tab5Id - a.tab5Id) || a.session.localeCompare(b.session));
    recoveredSessions.sort((a, b) => (b.tab5Id - a.tab5Id) || a.session.localeCompare(b.session));
    const warnings = damagedSessions.map(d => `Session ${d.session} could not be imported: ${d.reason}`);

    if (!sessions.length && !rootEvp.length && !rootEvid.length) {
      if (damagedSessions.length) {
        const label = damagedSessions.length === 1 ? 'GhostTrap session' : 'GhostTrap sessions';
        const detail = damagedSessions.map(d => `${d.session} (${d.reason})`).join('; ');
        const err = Error(`Could not import damaged ${label}: ${detail}`);
        err.damagedSessions = damagedSessions;
        err.warnings = warnings;
        throw err;
      }
      throw Error('No Tab5 GhostTrap GT/ logs, EVP_*.WAV, or EVID_*.BMP files were found in that folder.');
    }
    return { sessions, rootEvp, rootEvid, warnings, damagedSessions, recoveredSessions };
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
      run.tab5 ? 'GhostTrap Tab5 microSD session export' : run.camera ? 'GhostTrap local camera log' : 'GhostTrap microSD example',
      run.camera ? 'The camera measured changes in brightness. This log contains no photos, video, or audio.' :
        run.tab5 ? 'Imported from a Tab5 microSD hunt folder.' :
        'GhostTrap simulated all sensor readings, events, audio clips, and images.',
      'Open events.csv to find an event by timestamp. The starred column shows your selections.',
      run.camera ? 'The peak column shows the changed area as a percentage at the trigger.' :
        'The peak column shows the highest PKE score for each event. A vertical bar separates multiple sources.',
      'Use elapsed_s to find the same second in readings.csv. A gap has no sensor values.',
      'Each timestamp includes the UTC offset at the start of the session.',
      'The optional WAV files in clips/ contain mono audio at 16 kHz.',
      'The optional 24-bit BMP files in frames/ store 640 x 360 images.',
      'The optional 60-step 15 fps GRD files in grids/ open in tools/motion-viewer.html.',
      'Open session.json in the simulator to review the session.',
    ].join('\r\n') + '\r\n');
    const cleanRun = {
      ...run,
      tab5Rows: undefined,
      events: run.events.map(({ bmpFile, wavFile, grdFile, rgbFiles, bmpImage, pcm, gtc2, streamFrames, ...rest }) => rest),
    };
    add('session.json', JSON.stringify(cleanRun));

    const events = ['timestamp,elapsed_s,sources,peak,starred,test,clip,frame,note'];
    run.events.forEach((event, index) => {
      const time = date(event.at);
      const name = time.toISOString().slice(0, 19).replaceAll(':', '-') + '_' + (index + 1);
      const clip = event.clip ? 'clips/' + name + '.wav' : '';
      const frame = event.frame ? 'frames/' + name + '.bmp' : '';
      const grid = event.trail ? 'grids/' + name + '.grd' : '';
      if (clip) add(clip, wav(event), time);
      if (frame) add(frame, bmp(event), time);
      if (grid) add(grid, encodeGrd(event.trail), time);
      events.push([timestamp(time), event.at, event.sources.join('|'), event.peak,
        event.saved, event.test, clip, frame, event.note || ''].join(','));
    });
    add('events.csv', events.join('\r\n') + '\r\n');

    const fields = run.camera ? ['motion_percent', 'brightness_percent'] : ['pke', 'sound_relative_dB', 'vibration_mg', 'motion_percent', 'radio_change_dB',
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

  Object.assign(Ghost, {
    archive, openLog, encodeGrd, decodeGrd, decodeBmp, decodeWav,
    openTab5Clip, parseTab5Log, openTab5Folder, formatTab5ImportSummary,
  });
})();
