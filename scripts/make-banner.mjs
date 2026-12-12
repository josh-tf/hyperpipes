// The README / ficsit.app banner, the pipe and parts lineups and the 512px logo (docs/media), composed from scripts/make-media.py's
// renders, as Hyperbelt's. Run: node scripts/make-banner.mjs   (needs Playwright's Chromium; OpenSans Bold from FONT)
import {readFile} from 'node:fs/promises';
const env = process.env;
const {chromium} = await import(env.PLAYWRIGHT ?? '/home/dev/.claude/skills/playwright-skill/node_modules/playwright/index.mjs');
const FONT = env.FONT ?? new URL('../../teleportlogistics/assets/vendor/OpenSans/OpenSans-Bold.ttf', import.meta.url).pathname;
const media = new URL('../docs/media/', import.meta.url).pathname;
const b64 = async p => (await readFile(p)).toString('base64');
const img = async n => `data:image/png;base64,${await b64(media + `render-${n}.png`)}`;
const face = await b64(FONT);
const PIPES = []; for (let t = 1; t <= 7; t++) PIPES.push(await img('pipe-mk' + t));
const [RUNS, JUNCTION, PUMP, TEE, BUFFER, INDUSTRIAL, VALVE, OVERFLOW] = await Promise.all(['pipe-runs', 'junction', 'pump', 'junction-t', 'buffer', 'buffer-industrial', 'valve', 'valve-overflow'].map(img));
// The other parts, with what each does, for the second listing graphic.
// [render, name, what it does, column width, image height]
const CONNECTORS = [[JUNCTION, 'Hyperjunction', '4-way, 60,000 m³/min', 230, 175], [TEE, 'Hyper T-Junction', '3-way, 60,000 m³/min', 230, 175],
  [PUMP, 'Hyperpump', '50 m lift, 60,000 m³/min', 320, 175],
  [VALVE, 'Hyper Valve', 'limits a pipe, 0 to 60,000 m³/min', 290, 175], [OVERFLOW, 'Hyper Overflow Valve', 'opens once what feeds it is full', 290, 175]];
const BUFFERS = [[BUFFER, 'Hyper Fluid Buffer', '400 m³, fills and drains at 60,000 m³/min', 340, 210],
  [INDUSTRIAL, 'Hyper Industrial Fluid Buffer', '2,400 m³, fills and drains at 60,000 m³/min', 340, 210]];
const lineup = (parts, h) => `<div style="height:100%;display:flex;flex-wrap:wrap;align-items:flex-end;align-content:space-evenly;justify-content:center;gap:0 20px;padding:10px 10px 14px">
    ${parts.map(([p, name, what, w, ih]) => `<div style="width:${w}px;text-align:center;white-space:nowrap"><div style="height:${h}px;display:flex;align-items:flex-end;justify-content:center"><img src="${p}" style="max-width:${w - 20}px;max-height:${ih}px"></div><div style="font:700 16px Plate;color:#ebf0ff;margin-top:12px">${name}</div><div style="font:700 12px Plate;color:#9fb3c3;margin-top:3px">${what}</div></div>`).join('')}</div>`;
// Tier light colours, Mk.1 to Flux (make-textures.py TIER_COLOURS), and the junction and pump's accent.
const colours = ['#28d7ff', '#ffaa1e', '#ff32c8', '#46ff5a', '#ff3c2d', '#965aff', '#ebf0ff'], rainbow = colours.join(',');
const TIERS = [['Mk.1', '1,200'], ['Mk.2', '2,400'], ['Mk.3', '6,000'], ['Mk.4', '15,000'], ['Mk.5', '30,000'], ['Mk.6', '60,000'], ['Flux', '600 to 60,000']];
const css = `@font-face{font-family:Plate;src:url(data:font/ttf;base64,${face});font-weight:700}
*{box-sizing:border-box}body{margin:0;overflow:hidden;font-family:Arial,sans-serif;
background:#1a2733;background-image:linear-gradient(rgba(255,255,255,.06) 1px,transparent 1px),linear-gradient(90deg,rgba(255,255,255,.06) 1px,transparent 1px),linear-gradient(rgba(255,255,255,.025) 1px,transparent 1px),linear-gradient(90deg,rgba(255,255,255,.025) 1px,transparent 1px);background-size:100px 100px,100px 100px,20px 20px,20px 20px}
img{filter:drop-shadow(0 14px 18px rgba(0,0,0,.45))}.t{font:700 74px/1 Plate;color:#f2f4f6;text-shadow:0 4px 10px #0009}`;
const pages = {
  'banner.png': [1600, 400, `<div style="display:flex;align-items:center;justify-content:space-between;height:100%;padding:0 50px 0 90px">
    <div><div style="font:700 14px Plate;letter-spacing:.3em;color:#7f97aa;margin-bottom:18px">SCHEMATIC // LOGISTICS</div>
      <div style="font:700 88px/1 Plate;letter-spacing:.055em;color:#f2f4f6">HYPERPIPES</div>
      <div style="white-space:nowrap;font-size:26px;color:#c9d6e0;margin-top:20px">Six tiers and the Flux. Up to 60,000 m³ a minute.</div>
      <div style="height:6px;width:340px;margin-top:22px;border-radius:3px;background:linear-gradient(90deg,${rainbow})"></div></div>
    <div style="display:flex;align-items:center;gap:26px"><img src="${RUNS}" style="width:480px">
      <div style="display:flex;flex-direction:column;align-items:center;gap:22px"><div style="display:flex;align-items:center;gap:16px"><img src="${PUMP}" style="width:195px"><img src="${VALVE}" style="width:125px"></div>
        <div style="display:flex;align-items:center;gap:12px"><img src="${JUNCTION}" style="width:104px"><img src="${TEE}" style="width:104px"><img src="${OVERFLOW}" style="width:104px"></div></div></div></div>`],
  // Listing graphic: every pipe, labelled with its limit.
  'lineup-pipes.png': [860, 440, `<div style="height:100%;display:flex;flex-wrap:wrap;align-content:center;justify-content:center;gap:14px 6px;padding:0 20px">
    ${PIPES.map((p, i) => `<div style="width:200px;text-align:center"><img src="${p}" style="width:180px"><div style="font:700 17px Plate;color:${colours[i]};margin-top:4px">${TIERS[i][0]}</div><div style="font:700 13px Plate;color:#9fb3c3">${TIERS[i][1]} m³/min</div></div>`).join('')}</div>`],
  // Listing graphics: the junctions, pump and valves, then the buffers, labelled.
  'lineup-connectors.png': [860, 530, lineup(CONNECTORS, 180)],
  'lineup-buffers.png': [860, 310, lineup(BUFFERS, 220)],
  'logo.png': [512, 512, `<div style="height:100%;display:flex;flex-direction:column;align-items:center;justify-content:space-between;padding:22px 0 26px">
    <div class=t style="font-size:66px">HYPERPIPES</div>
    <div style="position:relative;width:470px;height:300px"><img src="${RUNS}" style="position:absolute;left:0;top:0;width:470px">
      <img src="${PUMP}" style="position:absolute;right:0;bottom:-6px;width:210px"></div>
    <div class=t style="font-size:46px">UP TO 60k M³/MIN!</div></div>`],
};
const browser = await chromium.launch(env.CHROME ? {executablePath: env.CHROME} : {});
for (const [name, [w, h, body]] of Object.entries(pages)) {
  const page = await browser.newPage({viewport: {width: w, height: h}, deviceScaleFactor: 2});
  await page.setContent(`<style>${css}body{width:${w}px;height:${h}px}</style>${body}`);
  await page.evaluate(() => document.fonts.ready);
  await page.screenshot({path: media + name});
  await page.close();
}
await browser.close();
console.log('banner.png, lineup-pipes.png, lineup-connectors.png, lineup-buffers.png and logo.png written to', media);
