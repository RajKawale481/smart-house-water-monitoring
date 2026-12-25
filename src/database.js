import { DatabaseSync } from 'node:sqlite';

export async function openDatabase(path) {
  const db = new DatabaseSync(path); db.exec('PRAGMA journal_mode = WAL; PRAGMA foreign_keys = ON;');
  db.exec(`CREATE TABLE IF NOT EXISTS schema_migrations(version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL);
    CREATE TABLE IF NOT EXISTS settings(id INTEGER PRIMARY KEY CHECK(id=1), data TEXT NOT NULL);
    CREATE TABLE IF NOT EXISTS readings(id INTEGER PRIMARY KEY, at TEXT NOT NULL, ground REAL NOT NULL, upper_tank REAL NOT NULL, pump INTEGER NOT NULL, mode TEXT NOT NULL);
    CREATE TABLE IF NOT EXISTS events(id INTEGER PRIMARY KEY, at TEXT NOT NULL, type TEXT NOT NULL, details TEXT NOT NULL, severity TEXT NOT NULL DEFAULT 'info');`);
  db.prepare('INSERT OR IGNORE INTO schema_migrations VALUES(1,?)').run(new Date().toISOString());
  const insertReading=db.prepare('INSERT INTO readings(at,ground,upper_tank,pump,mode) VALUES(?,?,?,?,?)');
  const insertEvent=db.prepare('INSERT INTO events(at,type,details,severity) VALUES(?,?,?,?)');
  const getSettings=db.prepare('SELECT data FROM settings WHERE id=1'); const putSettings=db.prepare('INSERT INTO settings(id,data) VALUES(1,?) ON CONFLICT(id) DO UPDATE SET data=excluded.data');
  return {
    getSettings:()=>{const r=getSettings.get();return r?JSON.parse(r.data):null}, saveSettings:x=>putSettings.run(JSON.stringify(x)),
    reading:(at,s)=>insertReading.run(at,s.ground,s.upper,s.pump?1:0,s.mode),
    event:(at,type,details,severity='info')=>insertEvent.run(at,type,details,severity),
    events:(limit=80)=>db.prepare('SELECT id,at,type,details,severity FROM events ORDER BY id DESC LIMIT ?').all(Math.max(1,Math.min(500,limit))),
    readings:(limit=240)=>db.prepare('SELECT id,at,ground,upper_tank AS upper,pump,mode FROM readings ORDER BY id DESC LIMIT ?').all(Math.max(1,Math.min(2000,limit))).reverse(),
    csv:()=>{ const events=db.prepare('SELECT at,type,details,severity FROM events ORDER BY id DESC LIMIT 2000').all(); const readings=db.prepare('SELECT at,ground,upper_tank AS upper,pump,mode FROM readings ORDER BY id DESC LIMIT 2000').all(); const quote=x=>'"'+String(x??'').replaceAll('"','""')+'"'; const rows=[...events.map(r=>[r.at,'event',`${r.type}: ${r.details}`,'','','','']),...readings.map(r=>[r.at,'reading','',r.ground,r.upper,r.pump?'running':'stopped',r.mode])].sort((a,b)=>b[0].localeCompare(a[0])); return ['timestamp,record_type,details,ground_l,upper_l,pump,mode',...rows.map(r=>r.map(quote).join(','))].join('\r\n'); }
  };
}
