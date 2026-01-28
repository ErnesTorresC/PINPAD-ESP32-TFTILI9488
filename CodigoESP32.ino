#include <SPI.h>
#include <TFT_eSPI.h> 
#include <WiFi.h>
#include "time.h"
#include <Preferences.h>

// --- CONFIGURACIÓN HARDWARE Y MEMORIA ---
TFT_eSPI tft = TFT_eSPI(); 
Preferences prefs;

// --- DATOS WIFI Y HORA ---
const char* ssid     = "TP-Link_E2D4";
const char* password = "95115986";
const char* ntpServer = "pool.ntp.org";
const long  gmtOffset_sec = -21600; // Ajuste para México/Centroamérica
const int   daylightOffset_sec = 0;

// --- VARIABLES DE ESTADO ---
bool puertaAbierta = false;
enum EstadoSistema { BIENVENIDA, SOLICITAR_ID, SOLICITAR_PIN, MENU_USUARIO };
enum AccionPendiente { NINGUNA, ENTRAR_MENU, ABRIR_PUERTA, CERRAR_PUERTA };

EstadoSistema estadoActual = BIENVENIDA;
AccionPendiente accionSeleccionada = NINGUNA;

// --- COLORES ---
#define NEON_CYAN    0x07FF
#define NEON_PINK    0xF81F
#define NEON_GREEN   0x07E0
#define NEON_RED     0xF800
#define NEON_GOLD    0xFEA0
#define BLACK_DEEP   0x0000

struct Usuario {
  String id;
  String nombre;
  String pin;
  uint16_t color;
};

Usuario usuarios[4] = {
  {"1", "ADMIN",        "1111", NEON_GOLD},
  {"2", "DOCENTE",      "2222", NEON_CYAN},
  {"3", "INTENDENTE",   "3333", NEON_PINK},
  {"4", "ENCARGADO LAB","4444", NEON_GREEN}
};

int indexUsuarioEncontrado = -1;
String inputString = "";
int intentosFallidos = 0;

// Configuración Keypad
const int btnW = 58, btnH = 38, gap = 8;
const int offsetX = 35, offsetY = 80;
char keys[4][4] = {
  {'1','2','3', 'D'}, {'4','5','6', 'C'}, {'7','8','9', 'A'}, {'*','0','#', ' '}
};

// --- PROTOTIPOS ---
void drawWelcome();
void drawKeypad(String titulo);
void drawButton(int r, int c);
void updateDisplay(bool mask);
void drawUserMenu();
void drawBigButton(int x, int y, int w, int h, uint16_t col, String txt);
void drawAdminButton(int x, int y, int w, int h, uint16_t col, String txt);
void showTempMessage(String msg, uint16_t col);
void guardarUsuariosEnFlash();
void crearNuevoUsuario();
void editarNombreUsuario();
void mostrarListaUsuarios();



String tecladoLetras(String titulo) {
  String tempNombre = "";
  tft.fillScreen(BLACK_DEEP);
  tft.setTextColor(TFT_WHITE);
  tft.drawCentreString(titulo, 160, 10, 2);

  // Definición de teclas (3 filas)
  const char qwerty[3][10] = {
    {'Q','W','E','R','T','Y','U','I','O','P'},
    {'A','S','D','F','G','H','J','K','L',' '},
    {'Z','X','C','V','B','N','M','>','<'} // < es borrar, > es OK
  };

  int kw = 28, kh = 35, kGap = 4;
  int kOffX = 5, kOffY = 80;

  auto drawKeys = [&]() {
    tft.fillRect(0, 40, 320, 35, BLACK_DEEP);
    tft.drawRect(20, 40, 280, 30, NEON_CYAN);
    tft.drawCentreString(tempNombre, 160, 47, 2);

    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 10; c++) {
        if (qwerty[r][c] == ' ' && r == 1) continue; // Espacio vacío
        int kx = kOffX + (c * (kw + kGap));
        int ky = kOffY + (r * (kh + kGap));
        
        uint16_t color = NEON_CYAN;
        if (qwerty[r][c] == '<') color = NEON_RED;
        if (qwerty[r][c] == '>') color = NEON_GREEN;
        
        tft.drawRoundRect(kx, ky, kw, kh, 4, color);
        tft.setTextColor(color);
        tft.drawChar(qwerty[r][c], kx + 10, ky + 10, 2);
      }
    }
    // Botón de Espacio largo abajo
    tft.drawRoundRect(60, 200, 140, 35, 4, TFT_WHITE);
    tft.setTextColor(TFT_WHITE);
    tft.drawCentreString("ESPACIO", 130, 210, 2);
    // Botón Salir
    tft.drawRoundRect(210, 200, 100, 35, 4, NEON_RED);
    tft.setTextColor(NEON_RED);
    tft.drawCentreString("SALIR", 260, 210, 2);
  };

  drawKeys();

  while (true) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      // Botón SALIR
      if (tx > 210 && ty > 200) return ""; 
      
      // Botón ESPACIO
      if (tx > 60 && tx < 200 && ty > 200) {
        if (tempNombre.length() < 15) tempNombre += " ";
        drawKeys();
      }

      // Teclas normales
      int c = (tx - kOffX) / (kw + kGap);
      int r = (ty - kOffY) / (kh + kGap);

      if (r >= 0 && r < 3 && c >= 0 && c < 10) {
        char letra = qwerty[r][c];
        if (letra == '<') {
          if (tempNombre.length() > 0) tempNombre.remove(tempNombre.length() - 1);
        } else if (letra == '>') {
          if (tempNombre.length() > 0) return tempNombre;
        } else if (letra != ' ') {
          if (tempNombre.length() < 15) tempNombre += letra;
        }
        drawKeys();
        delay(200);
      }
    }
  }
}

// --- FUNCIONES DE TIEMPO ---
String getFormattedTime() {
  struct tm timeinfo;
  if(!getLocalTime(&timeinfo)) return "Error de Hora";
  char timeStringBuff[50];
  strftime(timeStringBuff, sizeof(timeStringBuff), "%d/%m/%Y %H:%M", &timeinfo);
  return String(timeStringBuff);
}

// --- LÓGICA DE INTERFAZ ---
void drawBigButton(int x, int y, int w, int h, uint16_t col, String txt) {
  tft.drawRoundRect(x, y, w, h, 10, col);
  tft.setTextColor(col);
  tft.drawCentreString(txt, x + (w / 2), y + (h / 2) - 8, 2);
}

void drawAdminButton(int x, int y, int w, int h, uint16_t col, String txt) {
  tft.drawRect(x, y, w, h, col);
  tft.setTextColor(col);
  tft.drawCentreString(txt, x + (w / 2), y + (h / 2) - 4, 1);
}

void drawWelcome() {
  tft.fillScreen(BLACK_DEEP);
  tft.setTextColor(TFT_WHITE);
  tft.drawCentreString("SISTEMA DE SEGURIDAD", 160, 15, 2);
  drawBigButton(40, 50, 240, 45, NEON_CYAN, "ENTRAR AL MENU");
  drawBigButton(40, 105, 240, 45, NEON_GREEN, "ABRIR PUERTA");
  drawBigButton(40, 160, 240, 45, NEON_RED, "CERRAR PUERTA");
  estadoActual = BIENVENIDA;
  accionSeleccionada = NINGUNA;
  intentosFallidos = 0;
  inputString = "";
}

void updateDisplay(bool mask) {
  tft.fillRect(offsetX, 45, 255, 30, BLACK_DEEP);
  tft.drawRect(offsetX, 45, 255, 30, NEON_CYAN);
  tft.setTextColor(TFT_WHITE);
  String toShow = "";
  if (mask) { for (uint i = 0; i < inputString.length(); i++) toShow += "*"; }
  else { toShow = inputString; }
  tft.drawCentreString(toShow, 160, 52, 2);
}

void drawButton(int r, int c) {
  int x = offsetX + (c * (btnW + gap));
  int y = offsetY + (r * (btnH + gap));
  char key = keys[r][c];
  if (key == ' ') return;
  uint16_t col = (key == 'A') ? NEON_GREEN : (key == 'C' ? NEON_RED : NEON_CYAN);
  tft.drawRoundRect(x, y, btnW, btnH, 6, col);
  tft.setTextColor(col);
  String lb = String(key);
  if(key == 'D') lb="DEL"; if(key == 'C') lb="CLR"; if(key == 'A') lb="OK";
  tft.drawString(lb, x + (btnW/2), y + (btnH/2), 2);
}

void drawKeypad(String titulo) {
  tft.setTextColor(TFT_WHITE);
  tft.drawCentreString(titulo, 160, 15, 2);
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) drawButton(r, c);
  }
  updateDisplay(estadoActual == SOLICITAR_PIN);
}

void showTempMessage(String msg, uint16_t col) {
  tft.fillRect(0, 45, 320, 30, BLACK_DEEP);
  tft.setTextColor(col);
  tft.drawCentreString(msg, 160, 52, 2);
  delay(1500);
}

void drawUserMenu() {
  tft.fillScreen(BLACK_DEEP);
  Usuario u = usuarios[indexUsuarioEncontrado];
  tft.setTextColor(u.color);
  tft.drawCentreString("PANEL: " + u.nombre, 160, 10, 2);
  tft.drawFastHLine(40, 30, 240, u.color);

  if (u.id == "1") { // ADMIN
    drawAdminButton(30, 45, 125, 45, NEON_CYAN,  "CREAR USUARIO");
    drawAdminButton(165, 45, 125, 45, NEON_RED,   "BORRAR USUARIO");
    drawAdminButton(30, 100, 125, 45, NEON_GOLD,  "EDITAR NOMBRE");
    drawAdminButton(165, 100, 125, 45, NEON_PINK,  "CAMBIAR PIN");
    drawAdminButton(30, 155, 260, 40, NEON_GOLD, "VER TODOS LOS IDS");
  } else {
    drawBigButton(40, 80, 240, 60, u.color, "MIS ACCESOS");
    drawBigButton(40, 150, 240, 30, NEON_CYAN, "ESTADO RED");
  }
  drawBigButton(40, 205, 240, 30, NEON_RED, "LOGOUT / SALIR");
  estadoActual = MENU_USUARIO;
}

void ejecutarAccionFinal() {
  tft.fillScreen(BLACK_DEEP);
  uint16_t userColor = usuarios[indexUsuarioEncontrado].color;
  String fechaHora = getFormattedTime();

  if (accionSeleccionada == ABRIR_PUERTA) {
    puertaAbierta = true;
    randomSeed(analogRead(0) + millis()); 
    int codigoAleatorio = random(1000, 9999);
    
    tft.setTextColor(userColor);
    tft.drawCentreString("ACCESO CONCEDIDO", 160, 20, 2);
    tft.drawFastHLine(40, 45, 240, userColor);
    tft.setTextColor(NEON_GOLD);
    tft.drawCentreString("TOKEN:", 160, 65, 2);
    tft.drawCentreString(String(codigoAleatorio), 160, 90, 4);
    tft.setTextColor(TFT_WHITE);
    tft.drawCentreString("ID: " + usuarios[indexUsuarioEncontrado].id + " - " + usuarios[indexUsuarioEncontrado].nombre, 160, 150, 2);
    tft.setTextColor(NEON_CYAN);
    tft.drawCentreString(fechaHora, 160, 185, 2);
    delay(5000);
    drawWelcome();
  } 
  else if (accionSeleccionada == CERRAR_PUERTA) {
    puertaAbierta = false;
    tft.setTextColor(NEON_RED);
    tft.drawCentreString("PUERTA ASEGURADA", 160, 80, 4);
    tft.setTextColor(TFT_WHITE);
    tft.drawCentreString("Cerrado por: " + usuarios[indexUsuarioEncontrado].nombre, 160, 130, 2);
    tft.setTextColor(NEON_CYAN);
    tft.drawCentreString(fechaHora, 160, 180, 2);
    delay(3000);
    drawWelcome();
  } 
  else {
    drawUserMenu();
  }
}

void processAction() {
  if (estadoActual == SOLICITAR_ID) {
    indexUsuarioEncontrado = -1;
    for (int i = 0; i < 4; i++) {
      if (inputString == usuarios[i].id) { indexUsuarioEncontrado = i; break; }
    }
    if (indexUsuarioEncontrado != -1) {
      estadoActual = SOLICITAR_PIN;
      inputString = "";
      tft.fillScreen(BLACK_DEEP);
      drawKeypad("HOLA " + usuarios[indexUsuarioEncontrado].nombre);
    } else {
      showTempMessage("ID DESCONOCIDO", NEON_RED);
      inputString = ""; updateDisplay(false);
    }
  } 
  else if (estadoActual == SOLICITAR_PIN) {
    if (inputString == usuarios[indexUsuarioEncontrado].pin) {
      intentosFallidos = 0;
      ejecutarAccionFinal();
    } else {
      intentosFallidos++;
      if (intentosFallidos >= 3) {
        tft.fillScreen(BLACK_DEEP);
        tft.setTextColor(NEON_RED);
        tft.drawCentreString("SISTEMA BLOQUEADO", 160, 110, 2);
        delay(3000);
        drawWelcome();
      } else {
        showTempMessage("ERROR " + String(intentosFallidos) + "/3", NEON_RED);
        inputString = ""; updateDisplay(true);
      }
    }
  }
}

void handleKeypadTouch(int tx, int ty) {
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      int x = offsetX + (c * (btnW + gap));
      int y = offsetY + (r * (btnH + gap));
      if (tx > x && tx < (x + btnW) && ty > y && ty < (y + btnH)) {
        char key = keys[r][c];
        tft.fillRoundRect(x, y, btnW, btnH, 6, TFT_WHITE);
        delay(70);
        drawButton(r, c);
        if (key == 'D') { if (inputString.length() > 0) inputString.remove(inputString.length() - 1); }
        else if (key == 'C') { inputString = ""; }
        else if (key == 'A') { processAction(); return; }
        else if (inputString.length() < 8) { inputString += key; }
        updateDisplay(estadoActual == SOLICITAR_PIN);
      }
    }
  }
}

void handleWelcomeTouch(int tx, int ty) {
  if (tx > 40 && tx < 280) {
    if (ty > 50 && ty < 95) accionSeleccionada = ENTRAR_MENU;
    else if (ty > 105 && ty < 150) {
      if(puertaAbierta) { showTempMessage("YA ESTA ABIERTA", NEON_GOLD); return; }
      accionSeleccionada = ABRIR_PUERTA;
    }
    else if (ty > 160 && ty < 205) {
      if(!puertaAbierta) { showTempMessage("YA ESTA CERRADA", NEON_GOLD); return; }
      accionSeleccionada = CERRAR_PUERTA;
    }
    if (accionSeleccionada != NINGUNA) {
      estadoActual = SOLICITAR_ID;
      inputString = "";
      tft.fillScreen(BLACK_DEEP);
      drawKeypad("IDENTIFICACION");
    }
  }
}

void handleMenuTouch(int tx, int ty) {
  if (ty > 205) { drawWelcome(); return; }
  
  if (usuarios[indexUsuarioEncontrado].id == "1") {
    // FILA 1 (y entre 45 y 90)
    if (ty > 45 && ty < 90) {
      if (tx < 160) crearNuevoUsuario(); // Lado Izquierdo
      else borrarUsuario();              // LADO DERECHO (CORREGIDO)
    }
    // Dentro de handleMenuTouch del Admin:
else if (ty > 100 && ty < 145) {
  if (tx < 160) {
    editarNombreUsuario();
  } else {
    cambiarPinAdmin(); // <--- Llamada a la nueva función
  }
}
// Dentro de handleMenuTouch (Sección Admin ID "1"):
else if (ty > 155 && ty < 195) {
    mostrarListaUsuarios(); // Llama a la nueva función de tabla
}

// ... resto del código del menú ...
  }
}

void guardarUsuariosEnFlash() {
  prefs.begin("seguridad", false);
  for (int i = 0; i < 4; i++) {
    String keyBase = "u" + String(i);
    prefs.putString((keyBase + "id").c_str(), usuarios[i].id);
    prefs.putString((keyBase + "nom").c_str(), usuarios[i].nombre);
    prefs.putString((keyBase + "pin").c_str(), usuarios[i].pin);
  }
  prefs.end();
}

void crearNuevoUsuario() {
  tft.fillScreen(BLACK_DEEP);
  tft.setTextColor(NEON_CYAN);
  tft.drawCentreString("CREAR NUEVO USUARIO", 160, 15, 2);

  // 1. SELECCIÓN DE SLOT CON BOTÓN SALIR
  tft.setTextColor(TFT_WHITE);
  tft.drawCentreString("ELIJA UN SLOT:", 160, 40, 1);
  
  for (int i = 1; i < 4; i++) {
    drawAdminButton(40, 65 + (i-1)*42, 240, 35, NEON_CYAN, "SLOT " + String(i) + ": " + usuarios[i].nombre);
  }
  // Botón Salir en la parte inferior
  drawBigButton(60, 200, 200, 35, NEON_RED, "CANCELAR Y SALIR");

  int slotSeleccionado = -1;
  while (slotSeleccionado == -1) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      if (tx > 60 && tx < 260 && ty > 200) { // Click en CANCELAR
        drawUserMenu();
        return; 
      }
      if (tx > 40 && tx < 280) {
        if (ty > 65 && ty < 100) slotSeleccionado = 1;
        else if (ty > 107 && ty < 142) slotSeleccionado = 2;
        else if (ty > 149 && ty < 184) slotSeleccionado = 3;
      }
    }
  }

  // 2. PEDIR ID (Con opción de salir en el teclado)
  inputString = "";
  tft.fillScreen(BLACK_DEEP);
  drawKeypad("NUEVO ID (ID: 'C' p/ SALIR)");
  
  while(true) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      int r_found = -1, c_found = -1;
      // Localizar tecla
      for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
          int x = offsetX + (c * (btnW + gap));
          int y = offsetY + (r * (btnH + gap));
          if (tx > x && tx < (x + btnW) && ty > y && ty < (y + btnH)) {
            r_found = r; c_found = c;
          }
        }
      }

      if (r_found != -1) {
        char key = keys[r_found][c_found];
        if (key == 'C' && inputString.length() == 0) { // Si presiona CLR estando vacío, sale
          drawUserMenu();
          return;
        }
        handleKeypadTouch(tx, ty); // Procesa la tecla normalmente
        if (key == 'A' && inputString.length() > 0) break; // OK presionado
      }
    }
  }
  
  String nuevoID = inputString;
  delay(300);

  // 3. PEDIR PIN
  inputString = "";
  tft.fillScreen(BLACK_DEEP);
  drawKeypad("NUEVO PIN PARA " + nuevoID);
  
  while(true) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      handleKeypadTouch(tx, ty);
      // Al presionar 'A' (OK) terminamos
      if (keys[(ty-offsetY)/(btnH+gap)][(tx-offsetX)/(btnW+gap)] == 'A' && inputString.length() >= 4) break;
    }
  }

  // 4. GUARDADO FINAL
  usuarios[slotSeleccionado].id = nuevoID;
  usuarios[slotSeleccionado].nombre = "USUARIO_" + nuevoID;
  usuarios[slotSeleccionado].pin = inputString; // El PIN capturado
  
  guardarUsuariosEnFlash();
  showTempMessage("USUARIO GUARDADO", NEON_GREEN);
  drawUserMenu();
}

void editarNombreUsuario() {
  tft.fillScreen(BLACK_DEEP);
  tft.setTextColor(NEON_GOLD);
  tft.drawCentreString("EDITAR NOMBRE", 160, 15, 2);

  // 1. SELECCIÓN DE USUARIO
  for (int i = 0; i < 4; i++) {
    drawAdminButton(40, 65 + (i * 38), 240, 32, usuarios[i].color, usuarios[i].nombre);
  }
  drawBigButton(60, 215, 200, 25, NEON_RED, "CANCELAR");

  int seleccionado = -1;
  while (seleccionado == -1) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      if (ty > 215) { drawUserMenu(); return; }
      if (tx > 40 && tx < 280) {
        if (ty > 65 && ty < 97) seleccionado = 0;
        else if (ty > 103 && ty < 135) seleccionado = 1;
        else if (ty > 141 && ty < 173) seleccionado = 2;
        else if (ty > 179 && ty < 211) seleccionado = 3;
      }
    }
  }

  // 2. LLAMAR AL TECLADO TÁCTIL
  String resultado = tecladoLetras("NUEVO NOMBRE ID:" + usuarios[seleccionado].id);

  if (resultado != "") {
    usuarios[seleccionado].nombre = resultado;
    guardarUsuariosEnFlash();
    showTempMessage("NOMBRE ACTUALIZADO", NEON_GREEN);
  } else {
    showTempMessage("CANCELADO", NEON_RED);
  }

  drawUserMenu();
}

void mostrarListaUsuarios() {
  tft.fillScreen(BLACK_DEEP);
  
  // Encabezado
  tft.setTextColor(NEON_GOLD);
  tft.drawCentreString("REGISTRO DE USUARIOS", 160, 10, 2);
  tft.drawFastHLine(20, 30, 280, NEON_GOLD);

  // Cabecera de Tabla
  tft.setTextColor(TFT_WHITE);
  tft.drawString("ID", 40, 45, 2);
  tft.drawString("NOMBRE", 100, 45, 2);
  tft.drawString("STATUS", 230, 45, 2);
  tft.drawFastHLine(20, 65, 280, TFT_WHITE);

  // Listado dinámico
  for (int i = 0; i < 4; i++) {
    int yPos = 80 + (i * 30);
    
    // Si el ID es "0" o el nombre contiene "VACIO", lo mostramos en gris
    if (usuarios[i].id == "0" || usuarios[i].id == "") {
      tft.setTextColor(TFT_DARKGREY);
      tft.drawString("-", 45, yPos, 2);
      tft.drawString("(Disponible)", 100, yPos, 2);
      tft.fillCircle(245, yPos + 8, 4, TFT_DARKGREY);
    } else {
      tft.setTextColor(usuarios[i].color);
      tft.drawString(usuarios[i].id, 45, yPos, 2);
      tft.drawString(usuarios[i].nombre, 100, yPos, 2);
      tft.fillCircle(245, yPos + 8, 4, NEON_GREEN); // Punto verde de activo
    }
  }

  // Botón para salir
  drawBigButton(60, 205, 200, 30, NEON_CYAN, "VOLVER AL PANEL");

  // Lógica de espera de toque para salir
  bool salir = false;
  while (!salir) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      if (tx > 60 && tx < 260 && ty > 205) {
        salir = true;
      }
    }
    delay(10);
  }

  drawUserMenu(); // Regresa al panel de administrador
}
void borrarUsuario() {
  tft.fillScreen(BLACK_DEEP);
  tft.setTextColor(NEON_RED);
  tft.drawCentreString("BORRAR USUARIO", 160, 15, 2);

  // 1. LISTA DE SELECCIÓN CON BOTÓN VOLVER
  tft.setTextColor(TFT_WHITE);
  tft.drawCentreString("SELECCIONE PARA ELIMINAR:", 160, 40, 1);
  
  for (int i = 1; i < 4; i++) {
    drawAdminButton(40, 65 + (i-1)*42, 240, 35, usuarios[i].color, "ID:" + usuarios[i].id + " " + usuarios[i].nombre);
  }

  // Botón para salir sin hacer nada
  drawBigButton(60, 200, 200, 35, NEON_CYAN, "VOLVER AL MENU");

  int seleccionado = -1;
  while (seleccionado == -1) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      // Si toca el botón VOLVER
      if (tx > 60 && tx < 260 && ty > 200) {
        drawUserMenu();
        return; 
      }
      // Selección de slots (1, 2 o 3)
      if (tx > 40 && tx < 280) {
        if (ty > 65 && ty < 100) seleccionado = 1;
        else if (ty > 107 && ty < 142) seleccionado = 2;
        else if (ty > 149 && ty < 184) seleccionado = 3;
      }
    }
  }

  // 2. CONFIRMACIÓN FINAL
  tft.fillScreen(BLACK_DEEP);
  tft.setTextColor(NEON_RED);
  tft.drawCentreString("¿ELIMINAR DEFINITIVAMENTE?", 160, 50, 2);
  
  tft.setTextColor(TFT_WHITE);
  tft.drawCentreString("Usuario: " + usuarios[seleccionado].nombre, 160, 85, 2);
  tft.drawCentreString("ID: " + usuarios[seleccionado].id, 160, 110, 2);

  // Botones de decisión
  drawAdminButton(40, 150, 110, 50, NEON_GREEN, "CANCELAR"); // No borrar
  drawAdminButton(170, 150, 110, 50, NEON_RED, "BORRAR");    // Sí borrar

  int confirmacion = 0; 
  while (confirmacion == 0) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      if (ty > 150 && ty < 200) {
        if (tx > 40 && tx < 150) confirmacion = 1; // Eligió Cancelar
        if (tx > 170 && tx < 280) confirmacion = 2; // Eligió Borrar
      }
    }
  }

  // 3. EJECUCIÓN O SALIDA
  if (confirmacion == 2) {
    // Resetear a valores de fábrica
    usuarios[seleccionado].id = "0"; 
    usuarios[seleccionado].nombre = "VACIO " + String(seleccionado);
    usuarios[seleccionado].pin = "0000";
    
    guardarUsuariosEnFlash(); // Impacto permanente
    showTempMessage("USUARIO BORRADO", NEON_RED);
  } else {
    showTempMessage("ACCION CANCELADA", NEON_CYAN);
  }

  drawUserMenu();
}


void cambiarPinAdmin() {
  tft.fillScreen(BLACK_DEEP);
  tft.setTextColor(NEON_PINK);
  tft.drawCentreString("REASIGNAR PIN", 160, 15, 2);

  // 1. SELECCIÓN DE USUARIO CON BOTÓN VOLVER
  tft.setTextColor(TFT_WHITE);
  tft.drawCentreString("ELIJA USUARIO:", 160, 40, 1);
  
  for (int i = 0; i < 4; i++) {
    drawAdminButton(40, 65 + (i*38), 240, 32, usuarios[i].color, usuarios[i].nombre);
  }
  
  drawBigButton(60, 210, 200, 30, NEON_CYAN, "VOLVER AL MENU");

  int seleccionado = -1;
  while (seleccionado == -1) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      if (tx > 60 && tx < 260 && ty > 210) { // Click en VOLVER
        drawUserMenu();
        return; 
      }
      if (tx > 40 && tx < 280) {
        if (ty > 65 && ty < 97) seleccionado = 0;
        else if (ty > 103 && ty < 135) seleccionado = 1;
        else if (ty > 141 && ty < 173) seleccionado = 2;
        else if (ty > 179 && ty < 211) seleccionado = 3;
      }
    }
  }

  // 2. CAPTURA DE NUEVO PIN CON OPCIÓN DE CANCELAR
  inputString = "";
  tft.fillScreen(BLACK_DEEP);
  // Instrucción: Si presionan 'C' (Clear) sin haber escrito nada, se sale.
  drawKeypad("NUEVO PIN (CLR p/ SALIR)");

  while(true) {
    uint16_t tx, ty;
    if (tft.getTouch(&tx, &ty)) {
      // Calculamos qué tecla se presionó de forma rápida
      int col = (tx - offsetX) / (btnW + gap);
      int fila = (ty - offsetY) / (btnH + gap);
      
      if (fila >= 0 && fila < 4 && col >= 0 && col < 4) {
        char key = keys[fila][col];
        
        // Lógica de Salida: 'C' con campo vacío
        if (key == 'C' && inputString.length() == 0) {
          drawUserMenu();
          return;
        }
        
        handleKeypadTouch(tx, ty); // Procesa la tecla
        
        // Si presiona 'A' (OK) y tiene al menos 4 dígitos
        if (key == 'A' && inputString.length() >= 4) break; 
      }
    }
  }

  // 3. GUARDADO FINAL
  usuarios[seleccionado].pin = inputString;
  guardarUsuariosEnFlash(); // Guardamos en memoria permanente
  
  tft.fillScreen(BLACK_DEEP);
  tft.setTextColor(NEON_GREEN);
  tft.drawCentreString("PIN ACTUALIZADO", 160, 100, 2);
  tft.setTextColor(TFT_WHITE);
  tft.drawCentreString("Usuario: " + usuarios[seleccionado].nombre, 160, 130, 2);
  
  delay(2000);
  drawUserMenu();
}

void setup() {
  Serial.begin(115200);
  tft.init();
  tft.setRotation(1);

  // Cargar Memoria
  prefs.begin("seguridad", false);
  if (prefs.isKey("u0id")) {
    for (int i = 0; i < 4; i++) {
      String keyBase = "u" + String(i);
      usuarios[i].id = prefs.getString((keyBase + "id").c_str(), usuarios[i].id);
      usuarios[i].nombre = prefs.getString((keyBase + "nom").c_str(), usuarios[i].nombre);
      usuarios[i].pin = prefs.getString((keyBase + "pin").c_str(), usuarios[i].pin);
    }
  } else {
    guardarUsuariosEnFlash(); 
  }
  prefs.end();

  // WiFi y Tiempo
  tft.fillScreen(BLACK_DEEP);
  tft.drawCentreString("CONECTANDO...", 160, 110, 2);
  WiFi.begin(ssid, password);
  int t = 0;
  while (WiFi.status() != WL_CONNECTED && t < 20) { delay(500); t++; }
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);

  uint16_t calData[5] = { 327, 3421, 290, 3447, 7 };
  tft.setTouch(calData);
  drawWelcome();
}

void loop() {
  uint16_t tx = 0, ty = 0;
  if (tft.getTouch(&tx, &ty)) {
    if (estadoActual == BIENVENIDA) handleWelcomeTouch(tx, ty);
    else if (estadoActual == SOLICITAR_ID || estadoActual == SOLICITAR_PIN) handleKeypadTouch(tx, ty);
    else if (estadoActual == MENU_USUARIO) handleMenuTouch(tx, ty);
    delay(200);
  }
}
