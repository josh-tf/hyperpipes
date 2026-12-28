// The README / ficsit.app banner, the 1024px logo and the pipe and parts line-ups (docs/media), from scripts/make-media.py's renders.
// Run: node scripts/make-banner.mjs   (see brand.mjs for what it needs)
import {banner, draw, lineup, logo} from './brand.mjs';
const render = n => `docs/media/render-${n}.png`;
const ink = '#0B5230', flat = {kind: 'flat'};
const TIERS = [['Mk.1', '1,200'], ['Mk.2', '2,400'], ['Mk.3', '6,000'], ['Mk.4', '15,000'], ['Mk.5', '30,000'], ['Mk.6', '60,000'], ['Flux', '600 to 60,000']];
await draw({
  'banner.png': banner({name: 'Hyperpipes', tagline: 'Higher capacity pipes, pumps, valves and buffers', floor: '#A9DDB9', ink,
    models: [[render('buffer'), 84, 30, 42], [render('buffer-industrial'), 124, 24, 62], [render('pipe-runs'), 0, 10, 116, 'flat'], [render('junction'), 98, 0, 42], [render('pump'), 148, 0, 58]]}),
  'logo.png': logo([[render('buffer-industrial'), 52, 19, 50], [render('pipe-runs'), 0, 8, 88, 'flat'], [render('junction'), 68, 0, 36]]),
  'lineup-pipes.png': lineup(ink, TIERS.map(([tier, limit], i) => [render(`pipe-mk${i + 1}`), tier, `${limit} m³/min`, flat]), {columns: 4, picture: 110}),
  'lineup-connectors.png': lineup(ink, [[render('junction'), 'Hyperjunction', '4-way, 60,000 m³/min'], [render('junction-t'), 'Hyper T-Junction', '3-way, 60,000 m³/min'],
    [render('pump'), 'Hyperpump', '50 m lift, 60,000 m³/min'],
    [render('valve'), 'Hyper Valve', 'limits a pipe, 0 to 60,000 m³/min'], [render('valve-overflow'), 'Hyper Overflow Valve', 'opens once what feeds it is full']], {columns: 3, picture: 150}),
  'lineup-buffers.png': lineup(ink, [[render('buffer'), 'Hyper Fluid Buffer', '400 m³, fills and drains at 60,000 m³/min', {cell: 320}],
    [render('buffer-industrial'), 'Hyper Industrial Fluid Buffer', '2,400 m³, fills and drains at 60,000 m³/min', {cell: 320}]], {columns: 2, picture: 210}),
});
