#!/usr/bin/env node
// Упаковка моделей Sculta (GLB) в бинарные форматы движка LiaDown.
//   node scripts/sculta_pack.mjs [build/models] [assets]
// Вход:  build/models/hammer.glb, shotgun.glb, launcher.glb, sculptor.glb,
//        build/models/prop_{crate,barrel,generator,totem,lamp,car}.glb
// Выход: assets/models.bin (LMD1 — полигональные модели для вида от первого лица)
//        assets/props.bin  (LVX1 — вокселизированные пропсы; поверхности заливаются до монолита)
//
// GLB читается напрямую (JSON + BIN чанки), без внешних зависимостей.
// Система координат: glTF Y-up (как экспортирует Sculta: x_sculta→x, z_sculta→y, y_sculta→−z).
import fs from "node:fs";
import path from "node:path";

const ROOT = path.resolve(path.dirname(new URL(import.meta.url).pathname), "..");
const SRC = path.resolve(process.argv[2] || path.join(ROOT, "build", "models"));
const OUT = path.resolve(process.argv[3] || path.join(ROOT, "assets"));

// ------------------------------------------------------------------ GLB
function parseGLB(file) {
  const buf = fs.readFileSync(file);
  if (buf.readUInt32LE(0) !== 0x46546c67) throw new Error(`${file}: не GLB`);
  let off = 12, json = null, bin = null;
  while (off < buf.length) {
    const len = buf.readUInt32LE(off), type = buf.readUInt32LE(off + 4);
    const data = buf.subarray(off + 8, off + 8 + len);
    if (type === 0x4e4f534a) json = JSON.parse(data.toString("utf8"));
    else if (type === 0x004e4942) bin = data;
    off += 8 + len + ((4 - (len % 4)) % 4);
  }
  if (!json || !bin) throw new Error(`${file}: нет JSON/BIN чанка`);
  return { json, bin };
}

const COMP = { 5120: [1, "getInt8"], 5121: [1, "getUint8"], 5122: [2, "getInt16"], 5123: [2, "getUint16"], 5125: [4, "getUint32"], 5126: [4, "getFloat32"] };
const NCOMP = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4, MAT4: 16 };

function readAccessor(g, bin, idx, asFloat) {
  const a = g.accessors[idx], bv = g.bufferViews[a.bufferView];
  const [cs, fn] = COMP[a.componentType];
  const nc = NCOMP[a.type];
  const stride = bv.byteStride || cs * nc;
  const base = (bv.byteOffset || 0) + (a.byteOffset || 0);
  const dv = new DataView(bin.buffer, bin.byteOffset, bin.byteLength);
  const out = new Float64Array(a.count * nc);
  const norm = a.normalized && asFloat;
  const scale = a.componentType === 5121 ? 255 : a.componentType === 5123 ? 65535 : a.componentType === 5120 ? 127 : 32767;
  for (let i = 0; i < a.count; i++) {
    for (let c = 0; c < nc; c++) {
      let v = dv[fn](base + i * stride + c * cs, true);
      if (norm) v = Math.max(v / scale, -1);
      out[i * nc + c] = v;
    }
  }
  return { data: out, count: a.count, nc };
}

// ------------------------------------------------------------------ матрицы (column-major)
const mul4 = (a, b) => {
  const r = new Float64Array(16);
  for (let c = 0; c < 4; c++) for (let rw = 0; rw < 4; rw++) {
    let s = 0;
    for (let k = 0; k < 4; k++) s += a[k * 4 + rw] * b[c * 4 + k];
    r[c * 4 + rw] = s;
  }
  return r;
};
function nodeMatrix(n) {
  if (n.matrix) return Float64Array.from(n.matrix);
  const [tx, ty, tz] = n.translation || [0, 0, 0];
  const [x, y, z, w] = n.rotation || [0, 0, 0, 1];
  const [sx, sy, sz] = n.scale || [1, 1, 1];
  const m = new Float64Array(16);
  m[0] = (1 - 2 * (y * y + z * z)) * sx; m[1] = (2 * (x * y + z * w)) * sx; m[2] = (2 * (x * z - y * w)) * sx;
  m[4] = (2 * (x * y - z * w)) * sy; m[5] = (1 - 2 * (x * x + z * z)) * sy; m[6] = (2 * (y * z + x * w)) * sy;
  m[8] = (2 * (x * z + y * w)) * sz; m[9] = (2 * (y * z - x * w)) * sz; m[10] = (1 - 2 * (x * x + y * y)) * sz;
  m[12] = tx; m[13] = ty; m[14] = tz; m[15] = 1;
  return m;
}
const xp = (m, x, y, z) => [m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14]];
const IDENT = Float64Array.from([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);

// обход сцены: список примитивов с мировыми матрицами
function collectPrimitives(g, bin) {
  const out = [];
  const scene = g.scenes[g.scene || 0];
  const visit = (ni, parent) => {
    const n = g.nodes[ni];
    const world = mul4(parent, nodeMatrix(n));
    if (n.mesh !== undefined) {
      for (const p of g.meshes[n.mesh].primitives) out.push({ prim: p, world, node: n.name || "" });
    }
    for (const c of n.children || []) visit(c, world);
  };
  for (const ni of scene.nodes) visit(ni, IDENT);
  return out;
}

// ------------------------------------------------------------------ цвет
const lin2srgb = (v) => {
  v = Math.max(0, Math.min(1, v));
  return v <= 0.0031308 ? 12.92 * v : 1.055 * Math.pow(v, 1 / 2.4) - 0.055;
};
function matColor(g, matIdx) {
  const m = matIdx !== undefined ? g.materials?.[matIdx] : null;
  let lin = m?.pbrMetallicRoughness?.baseColorFactor || [0.8, 0.8, 0.8, 1];
  const em = m?.emissiveFactor;
  if (em && (em[0] + em[1] + em[2]) > 0.02) lin = [em[0], em[1], em[2], 1];
  // шейдер модели трактует вершинный цвет как линейный (как и палитру вокселей kMats),
  // поэтому baseColorFactor пишется в u8 без sRGB-кодирования — цвета совпадают с задуманными в Sculta
  return [Math.round(Math.max(0, Math.min(1, lin[0])) * 255), Math.round(Math.max(0, Math.min(1, lin[1])) * 255), Math.round(Math.max(0, Math.min(1, lin[2])) * 255), Math.round((lin[3] ?? 1) * 255)];
}

// ------------------------------------------------------------------ LMD1 (полигональные модели)
function buildModel(file, name) {
  const { json: g, bin } = parseGLB(file);
  const prims = collectPrimitives(g, bin);
  const verts = [], idx = [];
  for (const { prim, world } of prims) {
    if (prim.mode !== undefined && prim.mode !== 4) continue;
    const pos = readAccessor(g, bin, prim.attributes.POSITION, true);
    const nrm = prim.attributes.NORMAL !== undefined ? readAccessor(g, bin, prim.attributes.NORMAL, true) : null;
    const ind = prim.indices !== undefined ? readAccessor(g, bin, prim.indices, false) : null;
    const col = matColor(g, prim.material);
    const vbase = verts.length / 10;
    // нормаль-матрица: для жёстких преобразований достаточно вращения
    for (let i = 0; i < pos.count; i++) {
      const [x, y, z] = xp(world, pos.data[i * 3], pos.data[i * 3 + 1], pos.data[i * 3 + 2]);
      verts.push(x, y, z);
      let nx = 0, ny = 0, nz = 1;
      if (nrm) {
        nx = world[0] * nrm.data[i * 3] + world[4] * nrm.data[i * 3 + 1] + world[8] * nrm.data[i * 3 + 2];
        ny = world[1] * nrm.data[i * 3] + world[5] * nrm.data[i * 3 + 1] + world[9] * nrm.data[i * 3 + 2];
        nz = world[2] * nrm.data[i * 3] + world[6] * nrm.data[i * 3 + 1] + world[10] * nrm.data[i * 3 + 2];
        const l = Math.hypot(nx, ny, nz) || 1;
        nx /= l; ny /= l; nz /= l;
      }
      verts.push(nx, ny, nz, col[0] / 255, col[1] / 255, col[2] / 255, col[3] / 255);
    }
    if (ind) for (let i = 0; i < ind.count; i++) idx.push(vbase + ind.data[i]);
    else for (let i = 0; i < pos.count; i++) idx.push(vbase + i);
  }
  return { name, verts, idx };
}

// ------------------------------------------------------------------ LVX1 (воксельные пропсы)
const VOXEL_MATS = {
  air: 0, asphalt: 1, concrete: 2, brick: 3, wood: 4, metal: 5, glass: 6, dirt: 7, rubber: 8,
  red: 9, blue: 10, paint: 10, yellow: 11, orange: 12, accent: 12, target: 13, core: 13,
  explosive: 14, lamp: 15, light: 15, bulb: 15, leaves: 16, white: 17, darkwood: 18, stone: 19,
  neon: 20, emitter: 20, sand: 21, steel_dark: 22, iron: 22, gold: 23,
  steel: 5, silver: 5, chrome: 5, tinted: 6, hazard: 11, glow: 15, wood_dark: 18, dark_metal: 22,
};
function matIdForName(n) {
  if (!n) return 2;
  const k = String(n).toLowerCase();
  if (k in VOXEL_MATS) return VOXEL_MATS[k];
  for (const part of k.split(/[_\-.\s]+/)) if (part in VOXEL_MATS) return VOXEL_MATS[part];
  return 2;
}

function voxelize(file, name, vs) {
  const { json: g, bin } = parseGLB(file);
  const prims = collectPrimitives(g, bin);
  const tris = [];
  let minX = 1e9, minY = 1e9, minZ = 1e9, maxX = -1e9, maxY = -1e9, maxZ = -1e9;
  for (const { prim } of prims) {
    if (prim.mode !== undefined && prim.mode !== 4) continue;
    const pos = readAccessor(g, bin, prim.attributes.POSITION, true);
    const ind = prim.indices !== undefined ? readAccessor(g, bin, prim.indices, false) : null;
    const matName = prim.material !== undefined ? g.materials[prim.material]?.name : "";
    const matId = matIdForName(matName);
    const pts = [];
    for (let i = 0; i < pos.count; i++) {
      const p = xp(ID_WORLD, pos.data[i * 3], pos.data[i * 3 + 1], pos.data[i * 3 + 2]);
      pts.push(p);
    }
    void xp;
    for (let i = 0; i < pos.count; i++) {
      const p = pts[i];
      if (p[0] < minX) minX = p[0]; if (p[0] > maxX) maxX = p[0];
      if (p[1] < minY) minY = p[1]; if (p[1] > maxY) maxY = p[1];
      if (p[2] < minZ) minZ = p[2]; if (p[2] > maxZ) maxZ = p[2];
    }
    const n = ind ? ind.count : pos.count;
    for (let i = 0; i + 2 < n; i += 3) {
      const a = pts[ind ? ind.data[i] : i], b = pts[ind ? ind.data[i + 1] : i + 1], c = pts[ind ? ind.data[i + 2] : i + 2];
      tris.push([a, b, c, matId]);
    }
  }
  const ex = maxX - minX, ey = maxY - minY, ez = maxZ - minZ;
  const nx = Math.max(1, Math.round(ex / vs)), ny = Math.max(1, Math.round(ey / vs)), nz = Math.max(1, Math.round(ez / vs));
  const N = nx * ny * nz;
  const grid = new Uint8Array(N);
  const cell = (x, y, z) => (y * nz + z) * nx + x;
  const put = (p, m) => {
    let ix = Math.floor(((p[0] - minX) / ex) * nx), iy = Math.floor(((p[1] - minY) / ey) * ny), iz = Math.floor(((p[2] - minZ) / ez) * nz);
    if (ix < 0) ix = 0; else if (ix >= nx) ix = nx - 1;
    if (iy < 0) iy = 0; else if (iy >= ny) iy = ny - 1;
    if (iz < 0) iz = 0; else if (iz >= nz) iz = nz - 1;
    const ci = cell(ix, iy, iz);
    if (grid[ci] === 0) grid[ci] = m;
  };
  const step = vs * 0.3;
  for (const [a, b, c, m] of tris) {
    // сетка барицентрических точек с шагом ~step (по самой длинной стороне)
    const e0 = Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
    const e1 = Math.hypot(c[0] - b[0], c[1] - b[1], c[2] - b[2]);
    const e2 = Math.hypot(a[0] - c[0], a[1] - c[1], a[2] - c[2]);
    const n = Math.max(1, Math.ceil(Math.max(e0, e1, e2) / step));
    for (let i = 0; i <= n; i++) {
      for (let j = 0; j <= n - i; j++) {
        const u = i / n, v = j / n, w = 1 - u - v;
        put([a[0] * w + b[0] * u + c[0] * v, a[1] * w + b[1] * u + c[1] * v, a[2] * w + b[2] * u + c[2] * v], m);
      }
    }
  }
  // 1) воздух снаружи (заливка от границы)
  const outside = new Uint8Array(N);
  const q = new Int32Array(N);
  let qh = 0, qt = 0;
  const pushOut = (ci) => { if (!grid[ci] && !outside[ci]) { outside[ci] = 1; q[qt++] = ci; } };
  for (let y = 0; y < ny; y++) for (let z = 0; z < nz; z++) for (let x = 0; x < nx; x++) {
    if (x === 0 || y === 0 || z === 0 || x === nx - 1 || y === ny - 1 || z === nz - 1) pushOut(cell(x, y, z));
  }
  while (qh < qt) {
    const ci = q[qh++];
    const x = ci % nx, z = Math.floor(ci / nx) % nz, y = Math.floor(ci / (nx * nz));
    if (x > 0) pushOut(ci - 1);
    if (x < nx - 1) pushOut(ci + 1);
    if (z > 0) pushOut(ci - nx);
    if (z < nz - 1) pushOut(ci + nx);
    if (y > 0) pushOut(ci - nx * nz);
    if (y < ny - 1) pushOut(ci + nx * nz);
  }
  // 2) замкнутые полости заполняем материалом ближайшей поверхности (BFS от всех твёрдых клеток)
  const fill = new Uint8Array(N);
  qh = 0; qt = 0;
  for (let ci = 0; ci < N; ci++) if (grid[ci]) { fill[ci] = grid[ci]; q[qt++] = ci; }
  const propagate = (from, to) => {
    if (grid[to] || outside[to] || fill[to]) return;
    fill[to] = fill[from];
    q[qt++] = to;
  };
  while (qh < qt) {
    const ci = q[qh++];
    const x = ci % nx, z = Math.floor(ci / nx) % nz, y = Math.floor(ci / (nx * nz));
    if (x > 0) propagate(ci, ci - 1);
    if (x < nx - 1) propagate(ci, ci + 1);
    if (z > 0) propagate(ci, ci - nx);
    if (z < nz - 1) propagate(ci, ci + nx);
    if (y > 0) propagate(ci, ci - nx * nz);
    if (y < ny - 1) propagate(ci, ci + nx * nz);
  }
  let solid = 0, filled = 0, target = 0;
  for (let ci = 0; ci < N; ci++) {
    if (!grid[ci] && fill[ci] && !outside[ci]) { grid[ci] = fill[ci]; filled++; }
    if (grid[ci]) { solid++; if (grid[ci] === 13) target++; }
  }
  return { name, nx, ny, nz, grid, solid, filled, target };
}
const ID_WORLD = Float64Array.from([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);

// ------------------------------------------------------------------ запись
function writeModels(models, file) {
  const chunks = [];
  const head = Buffer.alloc(8);
  head.write("LMD1", 0, "ascii");
  head.writeUInt32LE(models.length, 4);
  chunks.push(head);
  for (const m of models) {
    const h = Buffer.alloc(32);
    h.write(m.name.slice(0, 23), 0, "ascii");
    const vc = m.verts.length / 10, ic = m.idx.length;
    h.writeUInt32LE(vc, 24); h.writeUInt32LE(ic, 28);
    chunks.push(h);
    const vb = Buffer.alloc(vc * 24);
    for (let i = 0; i < vc; i++) {
      const o = i * 10, b = i * 24;
      vb.writeFloatLE(m.verts[o], b); vb.writeFloatLE(m.verts[o + 1], b + 4); vb.writeFloatLE(m.verts[o + 2], b + 8);
      const nx = Math.max(-1, Math.min(1, m.verts[o + 3])), ny = Math.max(-1, Math.min(1, m.verts[o + 4])), nz = Math.max(-1, Math.min(1, m.verts[o + 5]));
      vb.writeInt8(Math.round(nx * 127), b + 12); vb.writeInt8(Math.round(ny * 127), b + 13); vb.writeInt8(Math.round(nz * 127), b + 14);
      vb[b + 15] = 0;
      vb[b + 16] = Math.round(Math.max(0, Math.min(1, m.verts[o + 6])) * 255);
      vb[b + 17] = Math.round(Math.max(0, Math.min(1, m.verts[o + 7])) * 255);
      vb[b + 18] = Math.round(Math.max(0, Math.min(1, m.verts[o + 8])) * 255);
      vb[b + 19] = Math.round(Math.max(0, Math.min(1, m.verts[o + 9])) * 255);
    }
    chunks.push(vb);
    const ib = Buffer.alloc(ic * 4);
    for (let i = 0; i < ic; i++) ib.writeUInt32LE(m.idx[i], i * 4);
    chunks.push(ib);
  }
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, Buffer.concat(chunks));
}

function writeProps(props, file) {
  const chunks = [];
  const head = Buffer.alloc(8);
  head.write("LVX1", 0, "ascii");
  head.writeUInt32LE(props.length, 4);
  chunks.push(head);
  for (const p of props) {
    const h = Buffer.alloc(30);
    h.write(p.name.slice(0, 23), 0, "ascii");
    h.writeUInt16LE(p.nx, 24); h.writeUInt16LE(p.ny, 26); h.writeUInt16LE(p.nz, 28);
    chunks.push(h, Buffer.from(p.grid));
  }
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, Buffer.concat(chunks));
}

// ------------------------------------------------------------------ main
const VIEW_MODELS = ["hammer", "shotgun", "launcher", "sculptor"];
// пропс → размер вокселя в метрах (согласован с сеткой мира VOXEL=0.125 и картой «Промзона»)
const PROPS = [
  ["crate", 0.10], ["barrel", 0.10], ["generator", 0.125],
  ["totem", 0.125], ["lamp", 0.125], ["car", 0.10],
];

const models = [];
for (const name of VIEW_MODELS) {
  const f = path.join(SRC, name + ".glb");
  if (!fs.existsSync(f)) { console.warn(`пропуск: нет ${f}`); continue; }
  const m = buildModel(f, name);
  models.push(m);
  console.log(`модель ${name}: ${m.verts.length / 10} вершин, ${m.idx.length / 3} треугольников`);
}
writeModels(models, path.join(OUT, "models.bin"));

const props = [];
for (const [name, vs] of PROPS) {
  const f = path.join(SRC, "prop_" + name + ".glb");
  if (!fs.existsSync(f)) { console.warn(`пропуск: нет ${f}`); continue; }
  const p = voxelize(f, name, vs);
  props.push(p);
  console.log(`пропс ${name}: ${p.nx}×${p.ny}×${p.nz} (x×вверх×z), твёрдых вокселей ${p.solid} (долито ${p.filled}, target ${p.target})`);
}
writeProps(props, path.join(OUT, "props.bin"));
console.log(`готово: ${path.join(OUT, "models.bin")}, ${path.join(OUT, "props.bin")}`);
