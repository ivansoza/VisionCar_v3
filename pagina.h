// Página de control que sirve el ESP32 en http://IP/
#pragma once
#include <pgmspace.h>

const char PAGINA_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>VisionCar</title>
<style>
  *{box-sizing:border-box}
  body{font-family:system-ui,sans-serif;background:#111;color:#eee;margin:0 auto;padding:12px;max-width:440px}
  h3{margin:16px 0 6px}
  details{margin-top:16px;border:1px solid #333;border-radius:8px;padding:8px 10px}
  summary{font-weight:bold;cursor:pointer}
  .ajuste{display:flex;justify-content:space-between;align-items:center;gap:8px;margin:8px 0}
  .ajuste input:not([type=checkbox]),.ajuste select{width:55%}
  .ajuste input[type=checkbox]{width:22px;height:22px}
  .nota{font-size:13px;color:#999}
  input,select,button{font-size:16px;padding:10px;border-radius:8px;border:1px solid #444;background:#222;color:#eee}
  button{cursor:pointer}
  .fila{display:flex;gap:6px;margin:6px 0;flex-wrap:wrap}
  .fila>*{flex:1;min-width:0}
  .cruz{display:grid;grid-template-columns:repeat(3,1fr);gap:6px}
  .cruz button{height:64px;font-size:24px;touch-action:none;user-select:none;-webkit-user-select:none}
  .cruz button.activo{background:#2563eb}
  .rojo{background:#b91c1c}
  #msg{min-height:20px;color:#facc15}
  .visor{position:relative;width:100%;aspect-ratio:4/3;background:#000;border-radius:8px;overflow:hidden}
  .visor img,.visor canvas{position:absolute;inset:0;width:100%;height:100%}
  #sinVideo{position:absolute;inset:0;display:flex;align-items:center;justify-content:center;color:#666;font-size:14px}
  .ia{border:1px solid #1e3a5f;background:#0b1622;border-radius:8px;padding:8px 10px;margin-top:8px;font-size:14px}
  .ia h4{margin:0 0 6px;display:flex;justify-content:space-between;align-items:center;font-size:15px}
  .metrica{display:grid;grid-template-columns:110px 1fr 44px;gap:6px;align-items:center;margin:4px 0}
  .barra{height:8px;background:#1f2937;border-radius:4px;overflow:hidden}
  .barra i{display:block;height:100%;width:0;background:#22d3ee;transition:width .2s}
  .barra.alerta i{background:#f97316}
  #sugerencia{font-weight:bold;color:#22d3ee;margin:6px 0}
  #bitacora{font-family:ui-monospace,monospace;font-size:11px;color:#7dd3fc;height:84px;overflow:hidden;background:#05101a;border-radius:6px;padding:4px 6px;margin-top:6px}
  .ia.manda{border-color:#22c55e;background:#0a1f14}
  .ia.bloqueada{border-color:#f97316}
  #iaEstado{font-weight:bold;margin:4px 0}
  #iaPermitir{width:100%;margin-top:6px;background:#166534}
  #iaPermitir:disabled{opacity:.5}
  .chip{font-size:11px;padding:2px 6px;border-radius:10px;background:#164e63;color:#a5f3fc}
</style>
</head>
<body>
  <div class="fila"><input id="clave" type="password" placeholder="Clave del auto"><button id="conectar">Conectar</button></div>
  <div id="msg"></div>
  <div id="estado">Sin conexión</div>

  <div class="visor">
    <div id="sinVideo">Conéctate para ver el video</div>
    <img id="video" crossorigin="anonymous" alt="">
    <canvas id="capa"></canvas>
  </div>

  <label class="nota"><input id="verVideo" type="checkbox" checked> Ver video aquí
    (apágalo si usas la laptop con <b>--sin-motores</b>)</label>

  <div class="ia" id="panelIA">
    <h4>🤖 IA de la laptop <span class="chip" id="iaChip">–</span></h4>
    <div id="iaEstado">Conéctate para ver el estado</div>
    <div>Comando: <span id="iaCmd">–</span> · Ruedas: <span id="iaRuedas">–</span></div>
    <button id="iaPermitir" disabled>Permitir IA</button>
    <p class="nota">Si manejas, detienes o usas una ruta desde aquí, la IA se bloquea hasta que
      presiones «Permitir IA». Mientras la IA está conectada, el video lo usa la laptop.</p>
  </div>

  <div class="ia">
    <h4>🧠 Análisis de visión <label><input id="iaOn" type="checkbox" checked> activo</label></h4>
    <div class="metrica">Movimiento <div class="barra"><i id="bMov"></i></div><span id="tMov">–</span></div>
    <div class="metrica">Obstáculo <div class="barra" id="barraObs"><i id="bObs"></i></div><span id="tObs">–</span></div>
    <div class="metrica">Bordes izq/der <div class="barra"><i id="bLado"></i></div><span id="tLado">–</span></div>
    <div class="metrica">Iluminación <div class="barra"><i id="bLuz"></i></div><span id="tLuz">–</span></div>
    <div id="sugerencia">Sugerencia: –</div>
    <div><span class="chip" id="modoIA">esperando video</span> · <span id="cuadros">0</span> cuadros · <span id="fpsIA">0</span> fps
      · rutas aprendidas: <span id="aprendidas">0</span></div>
    <div id="bitacora"></div>
  </div>

  <h3>Manejo (botones o W A S D)</h3>
  <label>Velocidad <span id="vtxt">200</span>
    <input id="vel" type="range" min="60" max="255" value="200" style="width:100%"></label>
  <div class="cruz">
    <span></span><button data-t="w">▲</button><span></span>
    <button data-t="a">◀</button><button id="paro" class="rojo">■</button><button data-t="d">▶</button>
    <span></span><button data-t="s">▼</button><span></span>
  </div>

  <h3>Entrenamiento</h3>
  <div class="fila">
    <button data-a="grabar">● Grabar</button>
    <button data-a="fin">Terminar</button>
    <button data-a="play">▶ Repetir</button>
    <button data-a="stop" class="rojo">Detener</button>
  </div>

  <h3>Guardar en el ESP32</h3>
  <div class="fila"><input id="nombre" value="ruta1" maxlength="20"><button data-a="guardar">Guardar</button></div>
  <div class="fila"><select id="lista"></select><button data-a="cargar">Cargar</button><button data-a="borrar">Borrar</button></div>

  <h3>Archivo en este dispositivo</h3>
  <div class="fila"><button id="bajar">Descargar ruta</button><button id="subir">Subir archivo</button></div>
  <input id="archivo" type="file" accept=".csv,.txt" hidden>

  <details id="ajustes">
    <summary>⚙ Ajustes del auto</summary>
    <p class="nota">Se guardan en la memoria del ESP32 y se conservan al apagarlo.</p>
    <h3>Red Wi-Fi del auto</h3>
    <div class="ajuste">Nombre de la red <input id="c_ap" maxlength="32"></div>
    <div class="ajuste">Contraseña (8+) <input id="c_pass" maxlength="63"></div>
    <div class="ajuste">Canal <select id="c_canal"></select></div>
    <div class="ajuste">Clave de esta página <input id="c_clave" maxlength="20"></div>
    <p class="nota">Si cambias la red, el auto se reinicia y tienes que volver a conectarte.</p>
    <h3>Motores</h3>
    <div class="ajuste">Invertir rueda izquierda <input id="c_invI" type="checkbox"></div>
    <div class="ajuste">Invertir rueda derecha <input id="c_invD" type="checkbox"></div>
    <div class="ajuste">Intercambiar motores <input id="c_swap" type="checkbox"></div>
    <div class="ajuste">Factor izquierdo (0.5-1) <input id="c_fI" type="number" min="0.5" max="1" step="0.01"></div>
    <div class="ajuste">Factor derecho (0.5-1) <input id="c_fD" type="number" min="0.5" max="1" step="0.01"></div>
    <div class="ajuste">Velocidad mínima <input id="c_vmin" type="number" min="0" max="200"></div>
    <div class="ajuste">Velocidad al abrir <input id="c_vini" type="number" min="60" max="255"></div>
    <div class="ajuste">Fail-safe (ms) <input id="c_fs" type="number" min="200" max="5000" step="50"></div>
    <h3>Cámara</h3>
    <div class="ajuste">Voltear imagen (de cabeza) <input id="c_vflip" type="checkbox"></div>
    <div class="ajuste">Imagen en espejo <input id="c_hmir" type="checkbox"></div>
    <div class="fila"><button id="guardarAjustes">Guardar ajustes</button><button id="fabrica" class="rojo">Valores de fábrica</button></div>
  </details>

<script>
const $ = id => document.getElementById(id);
let teclas = [];          // direcciones presionadas
let enviando = false, pendiente = false, conectado = false;

function guardarLocal(v){ try{ localStorage.setItem('clave', v) }catch(e){} }
try{ $('clave').value = localStorage.getItem('clave') || '' }catch(e){}

const aviso = t => $('msg').textContent = t;
const url = (ruta, extra={}) => ruta + '?' + new URLSearchParams({k:$('clave').value, ...extra});

async function pedir(ruta, extra, opciones={}){
  const control = new AbortController();
  const t = setTimeout(() => control.abort(), opciones.espera || 3000);
  try{
    const r = await fetch(url(ruta, extra), {...opciones, signal:control.signal});
    const texto = await r.text();
    if(!r.ok) throw new Error(texto);
    return texto;
  } finally { clearTimeout(t) }
}

// Convierte las teclas presionadas en velocidad de cada rueda
function velocidades(){
  const v = +$('vel').value, g = Math.round(v * 0.85), suave = Math.round(v * 0.55);
  const hay = t => teclas.includes(t);
  const lado = [...teclas].reverse().find(t => t==='a' || t==='d');
  const frente = [...teclas].reverse().find(t => t==='w' || t==='s');
  if(frente){
    const s = frente==='w' ? 1 : -1;
    return [s * (hay('a') && lado==='a' ? suave : v), s * (hay('d') && lado==='d' ? suave : v)];
  }
  if(lado==='a') return [-g, g];
  if(lado==='d') return [g, -g];
  return [0, 0];
}

// Solo hay una petición de movimiento a la vez, para que no lleguen en desorden
async function enviar(){
  if(enviando){ pendiente = true; return }
  enviando = true;
  do{
    pendiente = false;
    const [i, d] = velocidades();
    try{ await pedir('/cmd', {i, d}, {espera:400}) }
    catch(e){ aviso('Sin respuesta: ' + e.message) }
  } while(pendiente);
  enviando = false;
}

// Mientras haya algo presionado se reenvía, o el fail-safe detiene el auto
setInterval(() => { if(teclas.length && !enviando) enviar() }, 150);

function pintar(){
  document.querySelectorAll('[data-t]').forEach(b => b.classList.toggle('activo', teclas.includes(b.dataset.t)));
}
function presionar(t){ if(!teclas.includes(t)){ teclas.push(t); pintar(); enviar() } }
function soltar(t){ if(teclas.includes(t)){ teclas = teclas.filter(x => x!==t); pintar(); enviar() } }
function soltarTodo(){ if(teclas.length){ teclas = []; pintar(); enviar() } }

document.querySelectorAll('[data-t]').forEach(b => {
  b.addEventListener('pointerdown', e => { e.preventDefault(); b.setPointerCapture(e.pointerId); presionar(b.dataset.t) });
  ['pointerup','pointercancel','lostpointercapture'].forEach(ev => b.addEventListener(ev, () => soltar(b.dataset.t)));
  b.addEventListener('contextmenu', e => e.preventDefault());
});
const escribiendo = e => e.target.matches('input[type=text],input[type=password],input[type=number],input:not([type]),select');
addEventListener('keydown', e => {
  if(escribiendo(e)) return;
  const t = e.key.toLowerCase();
  if('wasd'.includes(t) && t.length===1){ e.preventDefault(); presionar(t) }
  if(t===' '){ e.preventDefault(); accion('stop') }
});
addEventListener('keyup', e => soltar(e.key.toLowerCase()));
addEventListener('blur', soltarTodo);
document.addEventListener('visibilitychange', () => { if(document.hidden) soltarTodo() });

async function accion(a){
  if(a==='borrar' && !$('lista').value) return;
  if(a==='stop'){ teclas = []; pintar() }
  const n = (a==='guardar') ? $('nombre').value : $('lista').value;
  try{
    aviso(await pedir('/accion', {a, n}));
    if(a==='guardar' || a==='borrar') await listar();
  }catch(e){ aviso(e.message) }
  estado();
}

async function listar(){
  const nombres = (await pedir('/rutas')).split('\n').filter(Boolean);
  $('lista').replaceChildren(...nombres.map(n => new Option(n, n)));
  $('aprendidas').textContent = nombres.length;
}

async function estado(){
  if(!conectado) return;
  try{
    const e = JSON.parse(await pedir('/estado'));
    const que = e.grabando ? '🔴 Grabando' : e.reproduciendo ? `▶ Paso ${e.paso} de ${e.pasos}` : 'En espera';
    $('estado').textContent = `${que} · ${e.pasos} pasos · ${(e.ms/1000).toFixed(1)} s`;
    pintarIA(e);
    iaConectada = e.ia;
    actualizarVideo();
  }catch(e){
    $('estado').textContent = 'Sin conexión';
    $('iaChip').textContent = '–';
    $('iaEstado').textContent = 'Sin conexión con el auto';
    $('panelIA').className = 'ia';
  }
}
setInterval(estado, 1000);

// ---------- IA de la laptop ----------
function pintarIA(e){
  const manda = e.ia && e.iaPermitida;
  $('panelIA').className = 'ia' + (manda ? ' manda' : e.iaPermitida ? '' : ' bloqueada');
  $('iaChip').textContent = e.ia ? 'conectada' : 'desconectada';
  $('iaEstado').textContent =
    manda           ? '🟢 La IA tiene el control' :
    e.ia            ? '🟠 IA bloqueada: control desde la página' :
    e.iaPermitida   ? 'Lista: abre el programa en la laptop' :
                      '🟠 IA bloqueada (programa cerrado)';
  $('iaCmd').textContent = e.iaCmd;
  $('iaRuedas').textContent = `${e.izq} / ${e.der}`;
  $('iaPermitir').disabled = e.iaPermitida;
}
$('iaPermitir').onclick = () => {
  $('iaPermitir').blur();
  if(confirm('El auto puede empezar a moverse solo. ¿Permitir la IA?')) accion('ia');
};

// El ESP32 solo transmite a UN cliente: si la IA está conectada, la página suelta el video
const VACIO = 'data:image/gif;base64,R0lGODlhAQABAAAAACH5BAEKAAEALAAAAAABAAEAAAICTAEAOw==';
let iaConectada = false, hayCamara = false, videoActivo = false;
function actualizarVideo(){
  const quiero = conectado && hayCamara && $('verVideo').checked && !iaConectada;
  if(quiero !== videoActivo){
    videoActivo = quiero;
    anterior = null;
    cctx.clearRect(0, 0, capa.width, capa.height);
    $('video').src = quiero ? `http://${location.hostname}:81/stream?t=${Date.now()}` : VACIO;
    if(!quiero) $('modoIA').textContent = 'sin video';
  }
  if(!quiero){
    $('sinVideo').style.display = 'flex';
    $('sinVideo').textContent = !conectado ? 'Conéctate para ver el video' :
      !hayCamara ? 'Cámara no detectada' :
      iaConectada ? '🤖 El video lo está usando la IA' : 'Video apagado';
  }
}
$('verVideo').onchange = actualizarVideo;

// ---------- Ajustes guardados en el ESP32 ----------
for(let c = 1; c <= 11; c++) $('c_canal').add(new Option(c, c));
const TEXTOS = ['ap','pass','clave','canal','fI','fD','vmin','vini','fs'];
const CASILLAS = ['invI','invD','swap','vflip','hmir'];

async function leerAjustes(){
  const c = JSON.parse(await pedir('/config'));
  TEXTOS.forEach(n => $('c_'+n).value = c[n]);
  CASILLAS.forEach(n => $('c_'+n).checked = c[n]);
  $('vel').value = c.vini; $('vtxt').textContent = c.vini;
  return c;
}

async function mandarAjustes(datos){
  const texto = await pedir('/config', {}, {method:'POST', body:new URLSearchParams(datos)});
  aviso(texto);
  return texto;
}

$('guardarAjustes').onclick = async () => {
  const datos = {};
  TEXTOS.forEach(n => datos[n] = $('c_'+n).value.trim());
  CASILLAS.forEach(n => datos[n] = $('c_'+n).checked ? '1' : '0');
  try{
    await mandarAjustes(datos);
    $('clave').value = datos.clave; guardarLocal(datos.clave);   // por si cambió la clave
    await leerAjustes();
  }catch(e){ aviso(e.message) }
};
$('fabrica').onclick = async () => {
  if(!confirm('¿Regresar todos los ajustes a los de fábrica?')) return;
  try{
    await mandarAjustes({fabrica:'1'});
    $('clave').value = ''; guardarLocal('');
    conectado = false;
    actualizarVideo();
    aviso('Valores de fábrica. Vuelve a conectarte con la clave original.');
  }catch(e){ aviso(e.message) }
};

async function conectar(){
  try{
    await listar();
    conectado = true;
    guardarLocal($('clave').value);
    const c = await leerAjustes();
    hayCamara = c.camara;
    $('clave').blur();
    aviso('Conectado');
    await estado();      // primero se ve si la IA usa el video; luego se abre
  }catch(e){ aviso(e.message) }
}

$('conectar').onclick = conectar;
$('vel').oninput = () => $('vtxt').textContent = $('vel').value;
$('paro').onclick = () => accion('stop');
document.querySelectorAll('[data-a]').forEach(b => b.onclick = () => { b.blur(); accion(b.dataset.a) });

$('bajar').onclick = async () => {
  try{
    const texto = await pedir('/ruta');
    if(!texto) return aviso('No hay ruta en memoria');
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([texto], {type:'text/csv'}));
    a.download = ($('nombre').value || 'ruta') + '.csv';
    a.click();
    URL.revokeObjectURL(a.href);
  }catch(e){ aviso(e.message) }
};
$('subir').onclick = () => $('archivo').click();
$('archivo').onchange = async () => {
  const f = $('archivo').files[0];
  if(!f) return;
  try{ aviso(await pedir('/ruta', {}, {method:'POST', body:await f.text()})) }
  catch(e){ aviso(e.message) }
  $('archivo').value = '';
  estado();
};
// =====================================================================
//  ANÁLISIS DE VISIÓN (corre en el navegador, no en el ESP32)
//  Cada ~150 ms se reduce el cuadro a 64x48 en escala de grises y se mide:
//   - movimiento: pixeles que cambiaron respecto al cuadro anterior
//   - obstáculo: densidad de bordes en la zona baja y central (frente al auto)
//   - lados: dónde hay menos bordes, para sugerir hacia dónde girar
//   - iluminación: brillo promedio
//  Si el navegador no deja leer los pixeles, pasa a MODO DEMO (simulado).
// =====================================================================
const AN = 64, AL = 48, CEL = 8;                 // tamaño del análisis y de cada celda
const mini = document.createElement('canvas'); mini.width = AN; mini.height = AL;
const mctx = mini.getContext('2d', {willReadFrequently:true});
const capa = $('capa'), cctx = capa.getContext('2d');
let anterior = null, cuadros = 0, demo = false, ultimoLog = '', tiempos = [];
const suave = {mov:0, obs:0, lado:0.5, luz:0};    // valores suavizados
const ema = (k, v, a=0.3) => suave[k] = suave[k] * (1-a) + v * a;

$('video').onload = () => { if(videoActivo) $('sinVideo').style.display = 'none' };
$('video').onerror = () => { if(!videoActivo) return; $('sinVideo').style.display = 'flex'; $('sinVideo').textContent = 'Sin video' };

function log(t){
  if(t === ultimoLog) return;
  ultimoLog = t;
  const d = document.createElement('div');
  d.textContent = new Date().toLocaleTimeString() + '  ' + t;
  $('bitacora').prepend(d);
  while($('bitacora').children.length > 8) $('bitacora').lastChild.remove();
}

function barra(id, v, texto){
  $('b'+id).style.width = Math.round(v*100) + '%';
  $('t'+id).textContent = texto ?? Math.round(v*100) + '%';
}

// Lee el cuadro actual; null si no hay video o el navegador lo bloquea
function leerCuadro(){
  const img = $('video');
  if(!img.naturalWidth) return null;
  try{
    mctx.drawImage(img, 0, 0, AN, AL);
    const d = mctx.getImageData(0, 0, AN, AL).data;
    const g = new Uint8Array(AN*AL);
    for(let i = 0; i < g.length; i++) g[i] = (d[i*4]*77 + d[i*4+1]*150 + d[i*4+2]*29) >> 8;
    return g;
  }catch(e){
    if(!demo){ demo = true; log('Lectura de pixeles bloqueada: modo demo') }
    return null;
  }
}

function analizarReal(g){
  let luz = 0, cambios = 0, bc = 0, bi = 0, bd = 0, nc = 0, nl = 0;
  const celdas = [];                               // celdas con movimiento
  const movCel = new Uint16Array((AN/CEL)*(AL/CEL));
  for(let y = 1; y < AL-1; y++) for(let x = 1; x < AN-1; x++){
    const i = y*AN + x, v = g[i];
    luz += v;
    if(anterior && Math.abs(v - anterior[i]) > 28){ cambios++; movCel[((y/CEL)|0)*(AN/CEL) + ((x/CEL)|0)]++ }
    const borde = Math.abs(g[i+1]-g[i-1]) + Math.abs(g[i+AN]-g[i-AN]) > 50;
    if(y > AL*0.45){                               // mitad baja: lo que está enfrente
      if(x > AN*0.3 && x < AN*0.7){ nc++; if(borde) bc++ }
      if(x < AN/2){ nl++; if(borde) bi++ } else if(borde) bd++;
    }
  }
  anterior = g;
  movCel.forEach((n, k) => { if(n > CEL*CEL*0.3) celdas.push(k) });
  const total = (AN-2)*(AL-2);
  return {
    luz: luz / total / 255,
    mov: Math.min(1, cambios / total * 4),
    obs: Math.min(1, Math.max(0, (bc/nc - 0.04) / 0.22)),
    lado: (bi + 1) / (bi + bd + 2),               // >0.5: más cosas a la izquierda
    celdas
  };
}

// Valores inventados pero creíbles (cuando no se puede leer el video)
function analizarDemo(){
  const t = performance.now() / 1000;
  const obs = Math.max(0, Math.sin(t*0.4) * 0.6 + 0.3 + Math.random()*0.08);
  const cx = (Math.sin(t*0.7)*0.35 + 0.5) * (AN/CEL) | 0, cy = (Math.cos(t*0.5)*0.25 + 0.5) * (AL/CEL) | 0;
  const celdas = Math.random() < 0.7 ? [cy*(AN/CEL)+cx, cy*(AN/CEL)+cx+1, (cy+1)*(AN/CEL)+cx] : [];
  return { luz: 0.55 + Math.sin(t*0.2)*0.05, mov: Math.abs(Math.sin(t*0.9))*0.5, obs,
           lado: 0.5 + Math.sin(t*0.3)*0.3, celdas };
}

function dibujar(r){
  const w = capa.clientWidth, h = capa.clientHeight, dpr = devicePixelRatio || 1;
  if(capa.width !== w*dpr){ capa.width = w*dpr; capa.height = h*dpr }
  cctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  cctx.clearRect(0, 0, w, h);
  const sx = w / (AN/CEL), sy = h / (AL/CEL);

  // Zona de frente: verde (libre) -> naranja (obstáculo)
  const o = suave.obs, col = o > 0.6 ? '249,115,22' : o > 0.35 ? '250,204,21' : '34,197,94';
  cctx.fillStyle = `rgba(${col},0.18)`; cctx.strokeStyle = `rgba(${col},0.9)`; cctx.lineWidth = 2;
  cctx.beginPath();
  cctx.moveTo(w*0.3, h*0.45); cctx.lineTo(w*0.7, h*0.45); cctx.lineTo(w*0.92, h); cctx.lineTo(w*0.08, h);
  cctx.closePath(); cctx.fill(); cctx.stroke();

  // Caja alrededor de todo lo que se movió
  if(r.celdas.length){
    let x0 = 99, y0 = 99, x1 = -1, y1 = -1;
    r.celdas.forEach(k => { const cx = k % (AN/CEL), cy = (k / (AN/CEL)) | 0;
      x0 = Math.min(x0, cx); y0 = Math.min(y0, cy); x1 = Math.max(x1, cx); y1 = Math.max(y1, cy) });
    cctx.strokeStyle = '#22d3ee'; cctx.lineWidth = 2;
    cctx.strokeRect(x0*sx, y0*sy, (x1-x0+1)*sx, (y1-y0+1)*sy);
    cctx.fillStyle = '#22d3ee'; cctx.font = 'bold 12px system-ui';
    cctx.fillText(`movimiento ${Math.round(Math.min(99, 50 + r.celdas.length*6))}%`, x0*sx + 3, Math.max(12, y0*sy - 4));
  }

  // Línea de escaneo y datos en pantalla
  const yScan = (performance.now() / 8) % h;
  cctx.fillStyle = 'rgba(34,211,238,0.25)'; cctx.fillRect(0, yScan, w, 2);
  cctx.fillStyle = 'rgba(0,0,0,0.55)'; cctx.fillRect(6, 6, 150, 20);
  cctx.fillStyle = '#a5f3fc'; cctx.font = '12px ui-monospace,monospace';
  cctx.fillText((demo ? 'DEMO' : 'VISION') + ` · ${cuadros} · ${$('fpsIA').textContent} fps`, 12, 20);
}

function pasoIA(){
  if(!$('iaOn').checked){ cctx.clearRect(0, 0, capa.width, capa.height); return }
  if(!videoActivo || (!$('video').naturalWidth && !demo)) return;
  const g = demo ? null : leerCuadro();
  const r = g ? analizarReal(g) : (demo ? analizarDemo() : null);
  if(!r) return;
  cuadros++;
  const ahora = performance.now();
  tiempos.push(ahora); while(tiempos.length && ahora - tiempos[0] > 1000) tiempos.shift();
  $('fpsIA').textContent = tiempos.length;
  $('cuadros').textContent = cuadros;
  $('modoIA').textContent = demo ? 'modo demo (simulado)' : 'análisis en vivo';

  ema('mov', r.mov); ema('obs', r.obs, 0.25); ema('lado', r.lado, 0.2); ema('luz', r.luz, 0.1);
  barra('Mov', suave.mov);
  barra('Obs', suave.obs);
  $('barraObs').classList.toggle('alerta', suave.obs > 0.6);
  barra('Lado', suave.lado, suave.lado > 0.55 ? 'izq' : suave.lado < 0.45 ? 'der' : '=');
  barra('Luz', suave.luz);

  let sug;
  if(suave.luz < 0.12) sug = 'Muy oscuro: no hay suficiente información';
  else if(suave.obs > 0.6) sug = 'Obstáculo cerca: girar a la ' + (suave.lado > 0.5 ? 'derecha ▶' : 'izquierda ◀');
  else if(suave.obs > 0.35) sug = 'Precaución: reducir velocidad';
  else sug = 'Camino libre: avanzar ▲';
  $('sugerencia').textContent = 'Sugerencia: ' + sug;
  log(sug + (suave.mov > 0.15 ? ' · movimiento detectado' : ''));
  dibujar(r);
}
setInterval(pasoIA, 150);

if($('clave').value) conectar();
</script>
</body>
</html>
)HTML";
