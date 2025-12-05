#include <Wire.h>
#include <LiquidCrystal_I2C.h>
LiquidCrystal_I2C screen(0x27, 16, 2); // LCD

#include <ESP32Servo.h>
Servo SELECTOR;

// ==== LIBRERÍAS WIFI / WEB ====
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>

// ==== LIBRERÍAS PARA FIREBASE (REST) ====
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

// ==== CONFIGURACIÓN WIFI ====
const char *ssid     = "DC-2.4G";
const char *password = "Lv25121802";

// ==== DATOS DE FIREBASE (RTDB) ====
const char *FIREBASE_HOST = "https://faja-transportadora-a1b1a-default-rtdb.firebaseio.com";
const char *RUTA_ESTADO   = "/faja_transportadora/estado_actual.json";
const char *RUTA_COMANDO  = "/faja_transportadora/comando.json";

WiFiClientSecure clienteFirebase;
HTTPClient httpFirebase;

// ==== SERVIDOR WEB LOCAL Y WEBSOCKET ====
AsyncWebServer servidorWeb(80);
AsyncWebSocket websocket("/ws");

// ==== FLAGS DE BOTONES VIRTUALES ====
bool botonStartVirtual  = false;
bool botonStopVirtual   = false;
bool botonResetVirtual  = false;
bool botonTurnoVirtual  = false;
bool palancaFajaVirtual = false;

// ==== ESTADO DE FAJA Y VELOCIDAD ====
bool fajaHabilitada = true;   // true = faja puede moverse
int  velocidadFaja  = 100;    // 0–255, PWM

// ==== PINES ====
const int PILOTO = 2;
const int Start  = 32;
const int Stop   = 33;
const int Reset  = 25;
const int Aux_T  = 4;

const int Sp = 14;
const int Sm = 27;
const int Sg = 26;

const int M_FP = 5;
const int V_FP = 18;

// ==== VARIABLES DE CONTEO ====
int Cp = 0;
int Cm = 0;
int Cg = 0;

// 0 = Mañana, 1 = Tarde, 2 = Noche
int cajasPeqTurno[3] = {0, 0, 0};
int cajasMedTurno[3] = {0, 0, 0};
int cajasGraTurno[3] = {0, 0, 0};

int  Turno        = 0;
String Horario[3] = {"Manana", "Tarde", "Noche"};

// ===== CONTROL DE DETECCIÓN =====
bool sensorOcupado             = false;
bool cajaYaContada             = false;
unsigned long tiempoInicioCaja = 0;
const unsigned long TIEMPO_ESPERA_CONTEO = 200;  // 1.5 segundos

// ===== MOTOR =====
bool motorEncendido = false;

// ===== COMANDOS FIREBASE =====
long ultimoIdComando = -1;

// ==== PROTOTIPOS ====
void enviarEstadoWeb();
void enviarEstadoFirebase();
void enviarEstadoTodo();
void revisarComandoFirebase();
void onWebSocketEvent(AsyncWebSocket      *server,
                      AsyncWebSocketClient *client,
                      AwsEventType         type,
                      void                *arg,
                      uint8_t             *data,
                      size_t               len);
void INDICADOR();
void Turn();
void Detectar();
void MOV();

// ===============================
//  PÁGINA WEB LOCAL (WEBSOCKET)
// ===============================
const char paginaWeb[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
  <meta charset="UTF-8">
  <title>Faja Transportadora ESP32</title>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <style>
    body { font-family: Arial, sans-serif; background:#111; color:#f0f0f0; margin:0; padding:16px; }
    h1 { text-align:center; }
    .contenedor { max-width:450px; margin:0 auto; }
    .tarjeta { background:#1e1e1e; padding:16px; border-radius:12px; margin-bottom:16px; box-shadow:0 0 8px rgba(0,0,0,0.4); }
    .titulo { font-size:18px; margin-bottom:8px; }
    .valores { display:flex; justify-content:space-between; font-size:16px; gap:12px; flex-wrap:wrap; }
    .etiqueta { color:#aaa; }
    .valor { font-weight:bold; }
    .botones { display:grid; grid-template-columns:repeat(2,1fr); gap:8px; margin-top:8px; }
    button { padding:10px; border:none; border-radius:8px; font-size:15px; cursor:pointer; }
    .btn-start { background:#28a745; color:white; }
    .btn-stop { background:#dc3545; color:white; }
    .btn-reset { background:#ffc107; color:#222; }
    .btn-turno { background:#007bff; color:white; grid-column:span 2; }
    .btn-palanca { background:#17a2b8; color:white; grid-column:span 2; }
    .estado { margin-top:8px; font-size:14px; color:#ccc; }
    .slider-contenedor { margin-top:10px; }
    .slider-contenedor input[type="range"] { width:100%; }
    .fila-vel { display:flex; align-items:center; gap:8px; margin-top:4px; }
    .fila-vel input[type="number"] { width:70px; padding:4px; border-radius:6px; border:1px solid #333; background:#111; color:#f0f0f0; }
    table { width:100%; border-collapse:collapse; font-size:14px; margin-top:8px; }
    th, td { border:1px solid #333; padding:4px; text-align:center; }
    th { background:#222; }

    .filtros {
      display:flex;
      flex-wrap:wrap;
      gap:8px;
      margin-top:8px;
      margin-bottom:8px;
      font-size:14px;
    }
    .filtros label {
      font-size:13px;
      color:#ccc;
    }
    .filtros input[type="date"] {
      background:#111;
      color:#f0f0f0;
      border:1px solid #333;
      border-radius:6px;
      padding:4px;
    }
    .botones-exportar {
      display:flex;
      flex-wrap:wrap;
      gap:8px;
      margin-top:8px;
    }
    .btn-exportar {
      padding:8px;
      border:none;
      border-radius:8px;
      font-size:13px;
      cursor:pointer;
      background:#444;
      color:#f0f0f0;
    }
  </style>
</head>
<body>
  <div class="contenedor">
    <h1>Faja ESP32</h1>

    <div class="tarjeta">
      <div class="titulo">Conteo de cajas</div>
      <div class="valores">
        <div>
          <div class="etiqueta">Caja Pequeña</div>
          <div class="valor" id="cp">0</div>
        </div>
        <div>
          <div class="etiqueta">Caja Mediana</div>
          <div class="valor" id="cm">0</div>
        </div>
        <div>
          <div class="etiqueta">Caja Grande</div>
          <div class="valor" id="cg">0</div>
        </div>
      </div>
      <div class="valores" style="margin-top:12px;">
        <div>
          <div class="etiqueta">Turno actual</div>
          <div class="valor" id="turno">-</div>
        </div>
        <div>
          <div class="etiqueta">Contador</div>
          <div class="valor" id="estadoPiloto">OFF</div>
        </div>
        <div>
          <div class="etiqueta">Faja</div>
          <div class="valor" id="estadoFaja">ON</div>
        </div>
      </div>
      <div class="slider-contenedor">
        <div class="etiqueta">Velocidad faja (PWM 0–255)</div>
        <div class="fila-vel">
          <input type="range" min="0" max="255" value="200" id="sliderVelocidad">
          <input type="number" min="0" max="255" value="200" id="inputVelocidad">
          <div class="valor" id="velocidadTexto">200</div>
        </div>
      </div>
    </div>

    <div class="tarjeta">
      <div class="titulo">Resumen por turno</div>
      <table>
        <tr>
          <th>Turno</th><th>Peq</th><th>Med</th><th>Gra</th>
        </tr>
        <tr>
          <td>Mañana</td><td id="m_p">0</td><td id="m_m">0</td><td id="m_g">0</td>
        </tr>
        <tr>
          <td>Tarde</td><td id="t_p">0</td><td id="t_m">0</td><td id="t_g">0</td>
        </tr>
        <tr>
          <td>Noche</td><td id="n_p">0</td><td id="n_m">0</td><td id="n_g">0</td>
        </tr>
      </table>
    </div>

    <div class="tarjeta">
      <div class="titulo">Historial y exportación</div>

      <div class="filtros">
        <div>
          <label for="f_inicio">Fecha inicio:</label><br>
          <input type="date" id="f_inicio">
        </div>
        <div>
          <label for="f_fin">Fecha fin:</label><br>
          <input type="date" id="f_fin">
        </div>
        <div style="display:flex; align-items:flex-end;">
          <button class="btn-exportar" onclick="cargarHistorial()">Cargar historial</button>
        </div>
      </div>

      <table id="tablaHistorial">
        <thead>
          <tr>
            <th>Fecha</th>
            <th>Hora</th>
            <th>Turno</th>
            <th>Tipo caja</th>
            <th>Cp</th>
            <th>Cm</th>
            <th>Cg</th>
          </tr>
        </thead>
        <tbody id="cuerpoHistorial">
          <!-- Filas llenadas por JS -->
        </tbody>
      </table>

      <div class="botones-exportar">
        <button class="btn-exportar" onclick="exportarCSV()">Exportar CSV</button>
        <button class="btn-exportar" onclick="exportarExcel()">Exportar Excel</button>
        <button class="btn-exportar" onclick="exportarPDF()">Exportar PDF</button>
      </div>
    </div>

    <div class="tarjeta">
      <div class="titulo">Controles</div>
      <div class="botones">
        <button class="btn-start" onclick="enviar('start')">Start</button>
        <button class="btn-stop" onclick="enviar('stop')">Stop</button>
        <button class="btn-reset" onclick="enviar('reset')">Reset</button>
        <button class="btn-turno" onclick="enviar('turno')">Cambiar turno</button>
        <button class="btn-palanca" onclick="enviar('faja_toggle')">Palanca faja ON/OFF</button>
      </div>
      <div class="estado" id="estadoConexion">Conectando...</div>
    </div>
  </div>

  <script>
    let ws;

    // Historial en el navegador
    let historialDatos = [];
    let ultimoCp = 0;
    let ultimoCm = 0;
    let ultimoCg = 0;

    function sincronizarVelocidadLocal(valor) {
      const v = Math.min(255, Math.max(0, parseInt(valor) || 0));
      const slider = document.getElementById('sliderVelocidad');
      const input  = document.getElementById('inputVelocidad');
      const texto  = document.getElementById('velocidadTexto');
      if (slider && slider.value != v) slider.value = v;
      if (input  && input.value  != v) input.value  = v;
      if (texto) texto.textContent = v;
    }

    function enviarVelocidad(valor) {
      const v = Math.min(255, Math.max(0, parseInt(valor) || 0));
      sincronizarVelocidadLocal(v);
      if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send('vel:' + v);
      }
    }

    function conectarWebSocket() {
      const proto = (location.protocol === 'https:') ? 'wss://' : 'ws://';
      ws = new WebSocket(proto + location.host + '/ws');

      ws.onopen = function() {
        document.getElementById('estadoConexion').textContent = 'Conectado';
      };

      ws.onclose = function() {
        document.getElementById('estadoConexion').textContent = 'Desconectado, reintentando...';
        setTimeout(conectarWebSocket, 2000);
      };

      ws.onmessage = function(evento) {
        try {
          const datos = JSON.parse(evento.data);

          if (datos.cp !== undefined) document.getElementById('cp').textContent = datos.cp;
          if (datos.cm !== undefined) document.getElementById('cm').textContent = datos.cm;
          if (datos.cg !== undefined) document.getElementById('cg').textContent = datos.cg;
          if (datos.turno !== undefined) document.getElementById('turno').textContent = datos.turno;

          if (datos.piloto !== undefined) {
            document.getElementById('estadoPiloto').textContent = datos.piloto ? 'ON' : 'OFF';
          }
          if (datos.faja !== undefined) {
            document.getElementById('estadoFaja').textContent = datos.faja ? 'ON' : 'OFF';
          }
          if (datos.velocidad !== undefined) {
            sincronizarVelocidadLocal(datos.velocidad);
          }

          if (datos.tp0 !== undefined) document.getElementById('m_p').textContent = datos.tp0;
          if (datos.tm0 !== undefined) document.getElementById('m_m').textContent = datos.tm0;
          if (datos.tg0 !== undefined) document.getElementById('m_g').textContent = datos.tg0;

          if (datos.tp1 !== undefined) document.getElementById('t_p').textContent = datos.tp1;
          if (datos.tm1 !== undefined) document.getElementById('t_m').textContent = datos.tm1;
          if (datos.tg1 !== undefined) document.getElementById('t_g').textContent = datos.tg1;

          if (datos.tp2 !== undefined) document.getElementById('n_p').textContent = datos.tp2;
          if (datos.tm2 !== undefined) document.getElementById('n_m').textContent = datos.tm2;
          if (datos.tg2 !== undefined) document.getElementById('n_g').textContent = datos.tg2;

          // Registrar historial usando este estado
          registrarHistorialDesdeEstado(datos);

        } catch (e) {
          console.error('Error al parsear mensaje', e);
        }
      };

      window.addEventListener('load', () => {
        const slider = document.getElementById('sliderVelocidad');
        const input  = document.getElementById('inputVelocidad');
        if (slider) {
          slider.addEventListener('input',  e => sincronizarVelocidadLocal(e.target.value));
          slider.addEventListener('change', e => enviarVelocidad(e.target.value));
        }
        if (input) {
          input.addEventListener('input',  e => sincronizarVelocidadLocal(e.target.value));
          input.addEventListener('change', e => enviarVelocidad(e.target.value));
        }
      });
    }

    // Registra en historial cada vez que aumentan los contadores
    function registrarHistorialDesdeEstado(datos) {
      const tieneCp = (datos.cp !== undefined);
      const tieneCm = (datos.cm !== undefined);
      const tieneCg = (datos.cg !== undefined);

      if (!tieneCp && !tieneCm && !tieneCg) return;

      const nuevoCp = tieneCp ? datos.cp : ultimoCp;
      const nuevoCm = tieneCm ? datos.cm : ultimoCm;
      const nuevoCg = tieneCg ? datos.cg : ultimoCg;

      const difCp = nuevoCp - ultimoCp;
      const difCm = nuevoCm - ultimoCm;
      const difCg = nuevoCg - ultimoCg;

      // Si bajan (por reset) o se mantienen, no agregamos al historial
      if (difCp <= 0 && difCm <= 0 && difCg <= 0) {
        ultimoCp = nuevoCp;
        ultimoCm = nuevoCm;
        ultimoCg = nuevoCg;
        return;
      }

      const turno = datos.turno !== undefined ? datos.turno : "-";
      const ahora = new Date();
      const timestamp = ahora.getTime();
      const anio = ahora.getFullYear();
      const mes  = String(ahora.getMonth() + 1).padStart(2, "0");
      const dia  = String(ahora.getDate()).padStart(2, "0");
      const fecha = `${anio}-${mes}-${dia}`;
      const hora  = ahora.toTimeString().slice(0, 8);

      function agregarRegistro(tipo, cp, cm, cg) {
        historialDatos.push({
          fechaCompleta: new Date(timestamp),
          fecha: fecha,
          hora: hora,
          turno: turno,
          tipo: tipo,
          cp: cp,
          cm: cm,
          cg: cg
        });
        if (historialDatos.length > 500) {
          historialDatos.shift();
        }
      }

      for (let i = 0; i < Math.max(0, difCp); i++) {
        agregarRegistro("pequena", nuevoCp, nuevoCm, nuevoCg);
      }
      for (let i = 0; i < Math.max(0, difCm); i++) {
        agregarRegistro("mediana", nuevoCp, nuevoCm, nuevoCg);
      }
      for (let i = 0; i < Math.max(0, difCg); i++) {
        agregarRegistro("grande", nuevoCp, nuevoCm, nuevoCg);
      }

      ultimoCp = nuevoCp;
      ultimoCm = nuevoCm;
      ultimoCg = nuevoCg;
    }

    function cargarHistorial() {
      aplicarFiltrosYRender();
    }

    function aplicarFiltrosYRender() {
      const fInicio = document.getElementById("f_inicio").value;
      const fFin    = document.getElementById("f_fin").value;

      let lista = historialDatos.slice();

      if (fInicio) {
        const inicio = new Date(fInicio + "T00:00:00");
        lista = lista.filter(reg => reg.fechaCompleta >= inicio);
      }

      if (fFin) {
        const fin = new Date(fFin + "T23:59:59");
        lista = lista.filter(reg => reg.fechaCompleta <= fin);
      }

      renderizarTablaHistorial(lista);
    }

    function renderizarTablaHistorial(lista) {
      const cuerpo = document.getElementById("cuerpoHistorial");
      cuerpo.innerHTML = "";

      lista.forEach(reg => {
        const fila = document.createElement("tr");
        fila.innerHTML = `
          <td>${reg.fecha}</td>
          <td>${reg.hora}</td>
          <td>${reg.turno}</td>
          <td>${reg.tipo}</td>
          <td>${reg.cp}</td>
          <td>${reg.cm}</td>
          <td>${reg.cg}</td>
        `;
        cuerpo.appendChild(fila);
      });
    }

    function obtenerRegistrosFiltrados() {
      const fInicio = document.getElementById("f_inicio").value;
      const fFin    = document.getElementById("f_fin").value;

      let lista = historialDatos.slice();

      if (fInicio) {
        const inicio = new Date(fInicio + "T00:00:00");
        lista = lista.filter(reg => reg.fechaCompleta >= inicio);
      }

      if (fFin) {
        const fin = new Date(fFin + "T23:59:59");
        lista = lista.filter(reg => reg.fechaCompleta <= fin);
      }

      return lista;
    }

    function exportarCSV() {
      const registros = obtenerRegistrosFiltrados();
      if (registros.length === 0) {
        alert("No hay datos para exportar.");
        return;
      }

      let lineas = [];
      lineas.push("Fecha,Hora,Turno,Tipo,Cp,Cm,Cg");

      registros.forEach(r => {
        lineas.push(
          `${r.fecha},${r.hora},${r.turno},${r.tipo},${r.cp},${r.cm},${r.cg}`
        );
      });

      const contenido = lineas.join("\n");
      const blob = new Blob([contenido], { type: "text/csv;charset=utf-8;" });
      const url = URL.createObjectURL(blob);

      const enlace = document.createElement("a");
      enlace.href = url;
      enlace.download = "historial_faja.csv";
      document.body.appendChild(enlace);
      enlace.click();
      document.body.removeChild(enlace);
      URL.revokeObjectURL(url);
    }

    function exportarExcel() {
      const registros = obtenerRegistrosFiltrados();
      if (registros.length === 0) {
        alert("No hay datos para exportar.");
        return;
      }

      let lineas = [];
      lineas.push("Fecha\tHora\tTurno\tTipo\tCp\tCm\tCg");

      registros.forEach(r => {
        lineas.push(
          `${r.fecha}\t${r.hora}\t${r.turno}\t${r.tipo}\t${r.cp}\t${r.cm}\t${r.cg}`
        );
      });

      const contenido = lineas.join("\n");
      const blob = new Blob([contenido], { type: "application/vnd.ms-excel" });
      const url = URL.createObjectURL(blob);

      const enlace = document.createElement("a");
      enlace.href = url;
      enlace.download = "historial_faja.xls";
      document.body.appendChild(enlace);
      enlace.click();
      document.body.removeChild(enlace);
      URL.revokeObjectURL(url);
    }

    function exportarPDF() {
      const tabla = document.getElementById("tablaHistorial");
      if (!tabla) {
        alert("No se encontró la tabla de historial.");
        return;
      }

      const ventana = window.open("", "_blank");
      ventana.document.write("<html><head><title>Historial faja</title>");
      ventana.document.write("<style>table{border-collapse:collapse;width:100%;font-size:12px;} th,td{border:1px solid #000;padding:4px;text-align:center;}</style>");
      ventana.document.write("</head><body>");
      ventana.document.write("<h3>Historial de conteos de la faja</h3>");
      ventana.document.write(tabla.outerHTML);
      ventana.document.write("</body></html>");
      ventana.document.close();
      ventana.focus();
      ventana.print();
    }

    function enviar(comando) {
      if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send(comando);
      }
    }

    conectarWebSocket();
  </script>
</body>
</html>
)rawliteral";

// ======================
//   ESTADO → WEB LOCAL
// ======================
void enviarEstadoWeb() {
  String json = "{";
  json += "\"cp\":" + String(Cp) + ",";
  json += "\"cm\":" + String(Cm) + ",";
  json += "\"cg\":" + String(Cg) + ",";
  json += "\"turno\":\"" + Horario[Turno] + "\",";
  json += "\"piloto\":" + String(digitalRead(PILOTO) == HIGH ? "true" : "false") + ",";
  json += "\"faja\":" + String(fajaHabilitada ? "true" : "false") + ",";
  json += "\"velocidad\":" + String(velocidadFaja) + ",";

  json += "\"tp0\":" + String(cajasPeqTurno[0]) + ",";
  json += "\"tm0\":" + String(cajasMedTurno[0]) + ",";
  json += "\"tg0\":" + String(cajasGraTurno[0]) + ",";

  json += "\"tp1\":" + String(cajasPeqTurno[1]) + ",";
  json += "\"tm1\":" + String(cajasMedTurno[1]) + ",";
  json += "\"tg1\":" + String(cajasGraTurno[1]) + ",";

  json += "\"tp2\":" + String(cajasPeqTurno[2]) + ",";
  json += "\"tm2\":" + String(cajasMedTurno[2]) + ",";
  json += "\"tg2\":" + String(cajasGraTurno[2]);
  json += "}";

  websocket.textAll(json);
}

// ======================
//   ESTADO → FIREBASE
// ======================
void enviarEstadoFirebase() {
  if (WiFi.status() != WL_CONNECTED) return;

  String url = String(FIREBASE_HOST) + String(RUTA_ESTADO);

  String json = "{";
  json += "\"cp\":" + String(Cp) + ",";
  json += "\"cm\":" + String(Cm) + ",";
  json += "\"cg\":" + String(Cg) + ",";
  json += "\"turno\":\"" + Horario[Turno] + "\",";
  json += "\"piloto\":" + String(digitalRead(PILOTO) == HIGH ? "true" : "false") + ",";
  json += "\"faja\":" + String(fajaHabilitada ? "true" : "false") + ",";
  json += "\"velocidad\":" + String(velocidadFaja) + ",";

  json += "\"tp0\":" + String(cajasPeqTurno[0]) + ",";
  json += "\"tm0\":" + String(cajasMedTurno[0]) + ",";
  json += "\"tg0\":" + String(cajasGraTurno[0]) + ",";

  json += "\"tp1\":" + String(cajasPeqTurno[1]) + ",";
  json += "\"tm1\":" + String(cajasMedTurno[1]) + ",";
  json += "\"tg1\":" + String(cajasGraTurno[1]) + ",";

  json += "\"tp2\":" + String(cajasPeqTurno[2]) + ",";
  json += "\"tm2\":" + String(cajasMedTurno[2]) + ",";
  json += "\"tg2\":" + String(cajasGraTurno[2]);
  json += "}";

  httpFirebase.begin(clienteFirebase, url);
  httpFirebase.addHeader("Content-Type", "application/json");
  int codigo = httpFirebase.PUT(json);
  httpFirebase.end();

  Serial.print("Firebase estado, codigo: ");
  Serial.println(codigo);
}

void enviarEstadoTodo() {
  enviarEstadoWeb();
  enviarEstadoFirebase();
}

// =======================
//   PARSEO SIMPLE JSON
// =======================
String extraerTexto(const String &json, const String &campo) {
  String patron = "\"" + campo + "\"";
  int idx = json.indexOf(patron);
  if (idx < 0) return "";
  idx = json.indexOf(":", idx);
  if (idx < 0) return "";
  idx = json.indexOf("\"", idx);
  if (idx < 0) return "";
  int fin = json.indexOf("\"", idx + 1);
  if (fin < 0) return "";
  return json.substring(idx + 1, fin);
}

long extraerEntero(const String &json, const String &campo) {
  String patron = "\"" + campo + "\"";
  int idx = json.indexOf(patron);
  if (idx < 0) return 0;
  idx = json.indexOf(":", idx);
  if (idx < 0) return 0;
  idx++;
  while (idx < (int)json.length() && (json[idx] == ' ' || json[idx] == '\"')) idx++;
  int fin = idx;
  while (fin < (int)json.length() && (json[fin] == '-' || (json[fin] >= '0' && json[fin] <= '9'))) fin++;
  String numStr = json.substring(idx, fin);
  return numStr.toInt();
}

// ======================
//   COMANDOS FIREBASE
// ======================
void revisarComandoFirebase() {
  if (WiFi.status() != WL_CONNECTED) return;

  static unsigned long ultimoCheck = 0;
  unsigned long ahora = millis();
  if (ahora - ultimoCheck < 400) return;
  ultimoCheck = ahora;

  String url = String(FIREBASE_HOST) + String(RUTA_COMANDO);
  httpFirebase.begin(clienteFirebase, url);
  int codigo = httpFirebase.GET();
  if (codigo == 200) {
    String payload = httpFirebase.getString();
    if (payload != "null" && payload.length() > 5) {
      Serial.print("Comando Firebase recibido: ");
      Serial.println(payload);

      long id    = extraerEntero(payload, "id");
      String tipo = extraerTexto(payload, "tipo");
      long valor = extraerEntero(payload, "valor");

      if (id != ultimoIdComando) {
        ultimoIdComando = id;

        if (tipo == "start") {
          botonStartVirtual = true;
        } else if (tipo == "stop") {
          botonStopVirtual = true;
        } else if (tipo == "reset") {
          botonResetVirtual = true;
        } else if (tipo == "turno") {
          botonTurnoVirtual = true;
        } else if (tipo == "faja_toggle") {
          fajaHabilitada = !fajaHabilitada;
          enviarEstadoTodo();
        } else if (tipo == "velocidad") {
          if (valor < 0)   valor = 0;
          if (valor > 255) valor = 255;
          velocidadFaja = (int)valor;
          enviarEstadoTodo();
        }
      }
    }
  }
  httpFirebase.end();
}

// ======================
//   MANEJADOR WEBSOCKET
// ======================
void onWebSocketEvent(AsyncWebSocket       *server,
                      AsyncWebSocketClient *client,
                      AwsEventType          type,
                      void                 *arg,
                      uint8_t              *data,
                      size_t                len) {
  if (type == WS_EVT_DATA) {
    String mensaje;
    for (size_t i = 0; i < len; i++) {
      mensaje += (char)data[i];
    }
    Serial.print("Comando WebSocket: ");
    Serial.println(mensaje);

    if (mensaje == "start") {
      botonStartVirtual = true;
    } else if (mensaje == "stop") {
      botonStopVirtual = true;
    } else if (mensaje == "reset") {
      botonResetVirtual = true;
    } else if (mensaje == "turno") {
      botonTurnoVirtual = true;
    } else if (mensaje == "faja_toggle") {
      fajaHabilitada = !fajaHabilitada;
      enviarEstadoTodo();
    } else if (mensaje.startsWith("vel:")) {
      int nuevaVel = mensaje.substring(4).toInt();
      if (nuevaVel < 0)   nuevaVel = 0;
      if (nuevaVel > 255) nuevaVel = 255;
      velocidadFaja = nuevaVel;
      enviarEstadoTodo();
    }
  }
}

// ======================
//         SETUP
// ======================
void setup() {
  Serial.begin(115200);
  delay(100);

  Serial.println("Conectando a WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("Conectado a WiFi, IP: ");
  Serial.println(WiFi.localIP());

  clienteFirebase.setInsecure();

  pinMode(PILOTO, OUTPUT);
  digitalWrite(PILOTO, LOW);

  SELECTOR.attach(19);

  pinMode(Start, INPUT_PULLUP);
  pinMode(Stop,  INPUT_PULLUP);
  pinMode(Reset, INPUT_PULLUP);
  pinMode(Aux_T, INPUT_PULLUP);

  pinMode(Sp, INPUT);
  pinMode(Sm, INPUT);
  pinMode(Sg, INPUT);

  pinMode(M_FP, OUTPUT);
  pinMode(V_FP, OUTPUT);

  screen.init();
  screen.backlight();
  screen.setCursor(0, 0); screen.print("Cp=");
  screen.setCursor(3, 0); screen.print(Cp);
  screen.setCursor(6, 0); screen.print("Cm=");
  screen.setCursor(9, 0); screen.print(Cm);
  screen.setCursor(0, 1); screen.print("Cg=");
  screen.setCursor(3, 1); screen.print(Cg);
  screen.setCursor(6, 1); screen.print("T=");
  screen.setCursor(8, 1); screen.print(Horario[Turno]);

  Serial.println("=== SISTEMA INICIADO ===");

  servidorWeb.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    request->send_P(200, "text/html", paginaWeb);
  });

  websocket.onEvent(onWebSocketEvent);
  servidorWeb.addHandler(&websocket);

  servidorWeb.begin();
  Serial.println("Servidor web iniciado.");

  enviarEstadoTodo();
}

// ======================
//      INDICADOR / BOTONES
// ======================
void INDICADOR() {
  bool startFisico = (digitalRead(Start) == LOW);
  bool stopFisico  = (digitalRead(Stop)  == LOW);
  bool resetFisico = (digitalRead(Reset) == LOW);

  bool startActivo = startFisico || botonStartVirtual;
  bool stopActivo  = stopFisico  || botonStopVirtual;
  bool resetActivo = resetFisico || botonResetVirtual;

  if (startActivo) {
    digitalWrite(PILOTO, HIGH);
    botonStartVirtual = false;
    enviarEstadoTodo();
  }
  else if (stopActivo) {
    digitalWrite(PILOTO, LOW);
    botonStopVirtual = false;
    enviarEstadoTodo();
  }
  else if (resetActivo) {
    Cp = Cm = Cg = 0;
    for (int i = 0; i < 3; i++) {
      cajasPeqTurno[i] = 0;
      cajasMedTurno[i] = 0;
      cajasGraTurno[i] = 0;
    }
    Turno = 0;

    screen.setCursor(3, 0); screen.print("  ");
    screen.setCursor(9, 0); screen.print("  ");
    screen.setCursor(3, 1); screen.print("  ");
    screen.setCursor(3, 0); screen.print(Cp);
    screen.setCursor(9, 0); screen.print(Cm);
    screen.setCursor(3, 1); screen.print(Cg);
    screen.setCursor(8, 1); screen.print("      ");
    screen.setCursor(8, 1); screen.print(Horario[Turno]);
    SELECTOR.write(90);

    for (int i = 0; i < 3; i++) {
      digitalWrite(PILOTO, HIGH); delay(80);
      digitalWrite(PILOTO, LOW);  delay(80);
    }

    sensorOcupado     = false;
    cajaYaContada     = false;
    botonResetVirtual = false;
    enviarEstadoTodo();
  }
}

// ======================
//   CAMBIO DE TURNO
// ======================
void Turn() {
  bool botonTurnoFisico = (digitalRead(Aux_T) == LOW);
  bool botonTurnoActivo = botonTurnoFisico || botonTurnoVirtual;

  if (botonTurnoActivo) {
    Turno++;
    if (Turno > 2) Turno = 0;

    screen.setCursor(8, 1); screen.print("      ");
    screen.setCursor(8, 1); screen.print(Horario[Turno]);

    botonTurnoVirtual = false;
    enviarEstadoTodo();
    delay(200);
  }
}

// ======================
//   DETECCIÓN DE CAJAS
// ======================
void Detectar() {
  // Solo cuenta si el sistema está activo
  if (digitalRead(PILOTO) != HIGH) {
    sensorOcupado = false;
    cajaYaContada = false;
    return;
  }

  bool hayCaja = (digitalRead(Sg) == LOW || digitalRead(Sm) == LOW || digitalRead(Sp) == LOW);

  // Cuando no hay caja, liberamos para permitir la siguiente
  if (!hayCaja) {
    sensorOcupado = false;
    cajaYaContada = false;
    return;
  }

  // Hay caja presente
  unsigned long ahora = millis();

  // Primera vez que se detecta esta caja
  if (!sensorOcupado) {
    sensorOcupado    = true;
    cajaYaContada    = false;
    tiempoInicioCaja = ahora;
    Serial.println(">> Caja detectada - iniciando espera para conteo");
    return;  // esperamos al siguiente loop
  }

  // Ya se detectó, pero aún no se ha contado
  if (!cajaYaContada && (ahora - tiempoInicioCaja >= TIEMPO_ESPERA_CONTEO)) {
    // Clasificar caja según combinación de sensores después de 1.5s
    bool Sg_estado = (digitalRead(Sg) == LOW);
    bool Sm_estado = (digitalRead(Sm) == LOW);
    bool Sp_estado = (digitalRead(Sp) == LOW);

    if (Sg_estado && Sm_estado && Sp_estado) {
      Cg++;
      cajasGraTurno[Turno]++;
      screen.setCursor(3, 1); screen.print("  ");
      screen.setCursor(3, 1); screen.print(Cg);
      SELECTOR.write(0);
      Serial.println(">> CAJA GRANDE detectada | Total: " + String(Cg));
    }
    else if (!Sg_estado && Sm_estado && Sp_estado) {
      Cm++;
      cajasMedTurno[Turno]++;
      screen.setCursor(9, 0); screen.print("  ");
      screen.setCursor(9, 0); screen.print(Cm);
      SELECTOR.write(90);
      Serial.println(">> CAJA MEDIANA detectada | Total: " + String(Cm));
    }
    else if (!Sg_estado && !Sm_estado && Sp_estado) {
      Cp++;
      cajasPeqTurno[Turno]++;
      screen.setCursor(3, 0); screen.print("  ");
      screen.setCursor(3, 0); screen.print(Cp);
      SELECTOR.write(180);
      Serial.println(">> CAJA PEQUEÑA detectada | Total: " + String(Cp));
    }
    else {
      Serial.print(">> Combinacion desconocida tras espera: Sg=");
      Serial.print(Sg_estado);
      Serial.print(" Sm=");
      Serial.print(Sm_estado);
      Serial.print(" Sp=");
      Serial.println(Sp_estado);
    }

    cajaYaContada = true;  // esta caja ya fue registrada
    enviarEstadoTodo();
  }
}

// ======================
//   CONTROL DEL MOTOR
// ======================
void MOV() {
  bool sistemaActivo = (digitalRead(PILOTO) == HIGH) && fajaHabilitada;

  if (!sistemaActivo) {
    digitalWrite(M_FP, LOW);
    analogWrite(V_FP, 0);
    if (motorEncendido) {
      Serial.println(">> Motor apagado (sistema inactivo)");
      motorEncendido = false;
    }
    return;
  }

  // Con el sistema activo, la faja SIEMPRE gira (no se detiene por cajas)
  digitalWrite(M_FP, HIGH);
  analogWrite(V_FP, velocidadFaja);
  if (!motorEncendido) {
    Serial.println(">> Motor encendido (modo continuo)");
    motorEncendido = true;
  }
}

// ======================
//         LOOP
// ======================
void loop() {
  INDICADOR();
  Turn();
  MOV();
  Detectar();
  websocket.cleanupClients();
  revisarComandoFirebase();
}