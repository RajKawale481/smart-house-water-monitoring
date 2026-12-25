import { openDatabase } from './database.js';
import { Simulator } from './simulator.js';

const json = (res, status, data) => { res.writeHead(status, { 'Content-Type':'application/json', 'Cache-Control':'no-store' }); res.end(JSON.stringify(data)); };
async function body(req) { let raw=''; for await (const chunk of req) raw+=chunk; if (raw.length>8000) throw Object.assign(new Error('Request is too large'),{status:413}); try { return raw ? JSON.parse(raw) : {}; } catch { throw Object.assign(new Error('Invalid JSON body'),{status:400}); } }
export async function createApp(path) {
  const db = await openDatabase(path); const sim = new Simulator(db); await sim.init();
  setInterval(() => sim.tick(), 1000).unref();
  async function handle(req,res,url) { try {
    if (req.method==='GET' && url.pathname==='/api/state') return json(res,200,sim.state());
    if (req.method==='GET' && url.pathname==='/api/events') return json(res,200,db.events(Number(url.searchParams.get('limit')||80)));
    if (req.method==='GET' && url.pathname==='/api/readings') return json(res,200,db.readings(Number(url.searchParams.get('limit')||240)));
    if (req.method==='GET' && url.pathname==='/api/report.csv') { const csv=db.csv(); res.writeHead(200,{'Content-Type':'text/csv; charset=utf-8','Content-Disposition':'attachment; filename="water-report.csv"'}); return res.end(csv); }
    if (req.method==='POST' && url.pathname==='/api/settings') return json(res,200,sim.updateSettings(await body(req)));
    if (req.method==='POST' && url.pathname==='/api/control') return json(res,200,sim.command(await body(req)));
    if (req.method==='POST' && url.pathname==='/api/level') return json(res,200,sim.setLevel(await body(req)));
    if (req.method==='POST' && url.pathname==='/api/reset') return json(res,200,sim.reset(await body(req)));
    return json(res,404,{error:'Route not found'});
  } catch(e) { return json(res,e.status||400,{error:e.message||'Request failed'}); } }
  return {handle};
}
