-- FXBOX 1.1
-- caja de efectos estéreo
-- con granulador de cinta
--
-- entrada + granos de la cinta
-- -> drive -> modulación
-- -> delay -> reverb -> EQ
--
-- E1 cambia de página
-- E2 / E3 los dos parámetros
--   de esa página
-- K2 enciende / apaga el
--   efecto de la página
--   (en CINTA: elegir cinta,
--   en GRANOS: salto al azar)
-- K3 congela la cinta
--   (el avance se guarda; al
--   descongelar vuelve a él)
--
-- páginas:
-- NIVELES  entrada / salida
-- CINTA    posición / avance
-- GRANOS   nivel / densidad
-- GRANOS 2 tamaño / dispersión
-- TONO     tono / variación
-- ESPACIO  apertura / reversa
-- DRIVE    cantidad / tono
-- MOD      velocidad / profund.
-- DELAY    tiempo / feedback
-- DELAY 2  tono / mezcla
-- REVERB   tamaño / mezcla
-- EQ       graves / agudos
-- EQ 2     frec. medios / medios
--
-- la cinta: K2 en la página
-- CINTA, o PARAMETERS > CINTA
-- > cinta. elige un WAV
-- (por ejemplo de audio/tape).
-- ojo: FXBOX no oye lo que
-- suena en el menú TAPE de
-- norns; carga el archivo aquí
-- y detén TAPE.
-- se carga entera en la RAM,
-- así que puede durar mucho
-- más que el buffer de softcut:
-- cada minuto ocupa ~11.5 MB.
-- una cinta de 40 min entra,
-- pero en una norns de 1 GB
-- es el límite cómodo.
--
-- más opciones en PARAMETERS:
-- tipo de drive y de modulación,
-- sincronía del delay, etc.
--
-- baja MONITOR en el mixer de
-- norns si solo quieres oír
-- la señal procesada.
--
-- necesita lib/Engine_FxBox.sc:
-- tras instalar, reinicia norns
-- (SYSTEM > RESTART).

engine.name = "FxBox"

local fileselect = require "fileselect"

local VERSION = "1.1"

-- ===========================================================================
-- estado
-- ===========================================================================
local pagina = 1
local pos = 0             -- cabezal de la cinta (0-1), llega del motor
local dur_cinta = 0       -- segundos cargados
local nombre_cinta = "sin cinta"
local congelada = false
local cargada = nil       -- ruta y límite de la cinta cargada
local nivel = {}          -- historia del nivel de salida, para el osciloscopio
local nivel_l, nivel_r = 0, 0
local HISTORIA = 64
for i = 1, HISTORIA do nivel[i] = 0 end

local DIVISIONES = { "libre", "1/4", "1/8", "1/8 punt.", "1/16", "1/4 tres.", "1/2" }
local BEATS = { nil, 1, 0.5, 0.75, 0.25, 2 / 3, 2 }

-- ===========================================================================
-- parámetros
-- ===========================================================================
local function cs(min, max, warp, step, default, unidad)
  return controlspec.new(min, max, warp, step or 0, default, unidad or "")
end

local function interruptor(id, nombre, cmd)
  params:add_option(id, nombre, { "apagado", "encendido" }, 1)
  params:set_action(id, function(x) engine[cmd](x - 1) end)
end

local function control(id, nombre, cmd, spec, formato)
  params:add_control(id, nombre, spec, formato)
  params:set_action(id, function(x) engine[cmd](x) end)
end

local function pct(p) return string.format("%d%%", math.floor(p:get() * 100 + 0.5)) end
local function db(p) return string.format("%+.1f dB", p:get()) end
local function hz(p)
  local v = p:get()
  return v >= 1000 and string.format("%.1f kHz", v / 1000) or string.format("%d Hz", math.floor(v))
end
local function seg(p)
  local v = p:get()
  return v < 1 and string.format("%d ms", math.floor(v * 1000 + 0.5)) or string.format("%.2f s", v)
end
local function semis(p) return string.format("%+.1f st", p:get()) end

local function tiempo_delay()
  local s = params:get("dly_sync")
  if s == 1 then return params:get("dly_tiempo") end
  return math.min(clock.get_beat_sec() * BEATS[s], 4)
end

local function aplicar_delay() engine.dlyTime(tiempo_delay()) end

local function minutos(s)
  return string.format("%d:%02d", math.floor(s / 60), math.floor(s % 60))
end

local function cargar(ruta)
  if ruta == nil or ruta == "" or ruta == "cancel" or ruta:sub(-1) == "/" then return end
  local canales, cuadros, sr = audio.file_info(ruta)
  if cuadros == nil or cuadros <= 0 then
    nombre_cinta = "archivo no válido"
    return
  end
  local limite = math.floor(params:get("cinta_max") * 60 * sr)
  local usar = math.min(cuadros, limite)
  local clave = ruta .. ":" .. usar
  if clave == cargada then return end
  cargada = clave
  dur_cinta = usar / sr
  nombre_cinta = ruta:match("[^/]*$")
  -- el motor deja el cabezal al principio cuando termina de cargar
  engine.load(ruta, usar < cuadros and usar or -1)
end

local function saltar()
  params:set("posicion", math.random())
end

local function elegir_cinta()
  fileselect.enter(_path.audio .. "tape/", function(ruta)
    if ruta ~= nil and ruta ~= "cancel" then params:set("cinta", ruta) end
  end)
end

local function agregar_parametros()
  params:add_separator("fxbox_titulo", "FXBOX " .. VERSION)

  params:add_group("fxbox_niveles", "NIVELES", 2)
  control("entrada", "entrada", "inLevel", cs(0, 2, "lin", 0.01, 1), pct)
  control("salida", "salida", "outLevel", cs(0, 2, "lin", 0.01, 1), pct)

  params:add_group("fxbox_cinta", "CINTA", 15)
  params:add_file("cinta", "cinta", _path.audio .. "tape/")
  params:set_action("cinta", cargar)
  params:add_control("cinta_max", "duración máx (min)", cs(1, 60, "lin", 1, 60, "min"))
  params:set_action("cinta_max", function() cargar(params:get("cinta")) end)
  params:add_control("posicion", "posición", cs(0, 1, "lin", 0.001, 0), pct)
  params:set_action("posicion", function(x) engine.seek(x) end)
  params:add_control("avance", "avance", cs(-4, 4, "lin", 0.01, 1),
    function(p) return string.format("%.2fx", p:get()) end)
  params:set_action("avance", function(x)
    if not congelada then engine.gSpeed(x) end
  end)
  control("granos", "nivel granos", "gLevel", cs(0, 1, "lin", 0.01, 0.8), pct)
  control("densidad", "densidad", "gDensity", cs(0.5, 100, "exp", 0, 12, "Hz"),
    function(p) return string.format("%.1f Hz", p:get()) end)
  control("tamano", "tamaño", "gSize", cs(0.01, 2, "exp", 0, 0.2), seg)
  control("dispersion", "dispersión", "gJitter", cs(0, 10, "lin", 0.01, 0.05), seg)
  control("tono", "tono", "gPitch", cs(-24, 24, "lin", 0.5, 0), semis)
  control("variacion", "variación tono", "gPitchRand", cs(0, 24, "lin", 0.1, 0), semis)
  control("apertura", "apertura estéreo", "gSpread", cs(0, 1, "lin", 0.01, 0.5), pct)
  control("reversa", "granos al revés", "gReverse", cs(0, 1, "lin", 0.01, 0), pct)
  params:add_option("disparo", "disparo de granos", { "regular", "al azar" }, 2)
  params:set_action("disparo", function(x) engine.gRandom(x - 1) end)
  params:add_option("congelar", "congelar", { "no", "sí" }, 1)
  params:set_action("congelar", function(x)
    local c = x == 2
    if c == congelada then return end
    congelada = c
    engine.gSpeed(c and 0 or params:get("avance"))
  end)
  params:add_trigger("salto", "salto al azar")
  params:set_action("salto", saltar)

  params:add_group("fxbox_drive", "DRIVE", 5)
  interruptor("drv_on", "drive", "drvOn")
  control("drv_cant", "cantidad", "drvAmt", cs(0, 1, "lin", 0.01, 0.3), pct)
  control("drv_tono", "tono", "drvTone", cs(200, 16000, "exp", 0, 6000), hz)
  params:add_option("drv_tipo", "tipo", { "suave", "duro", "plegado", "tibio" }, 1)
  params:set_action("drv_tipo", function(x) engine.drvType(x - 1) end)
  control("drv_mezcla", "mezcla", "drvMix", cs(0, 1, "lin", 0.01, 1), pct)

  params:add_group("fxbox_mod", "MODULACIÓN", 6)
  interruptor("mod_on", "modulación", "modOn")
  params:add_option("mod_tipo", "tipo", { "chorus", "flanger", "trémolo" }, 1)
  params:set_action("mod_tipo", function(x) engine.modType(x - 1) end)
  control("mod_vel", "velocidad", "modRate", cs(0.02, 12, "exp", 0, 0.5, "Hz"),
    function(p) return string.format("%.2f Hz", p:get()) end)
  control("mod_prof", "profundidad", "modDepth", cs(0, 1, "lin", 0.01, 0.5), pct)
  control("mod_fb", "feedback (flanger)", "modFb", cs(0, 0.95, "lin", 0.01, 0.3), pct)
  control("mod_mezcla", "mezcla", "modMix", cs(0, 1, "lin", 0.01, 0.5), pct)

  params:add_group("fxbox_delay", "DELAY", 7)
  interruptor("dly_on", "delay", "dlyOn")
  params:add_option("dly_sync", "sincronía", DIVISIONES, 1)
  params:set_action("dly_sync", aplicar_delay)
  params:add_control("dly_tiempo", "tiempo libre", cs(0.01, 4, "exp", 0, 0.375), seg)
  params:set_action("dly_tiempo", aplicar_delay)
  control("dly_fb", "feedback", "dlyFb", cs(0, 1.05, "lin", 0.01, 0.4), pct)
  control("dly_tono", "tono", "dlyTone", cs(300, 16000, "exp", 0, 4000), hz)
  control("dly_mezcla", "mezcla", "dlyMix", cs(0, 1, "lin", 0.01, 0.3), pct)
  params:add_option("dly_ping", "ping-pong", { "no", "sí" }, 1)
  params:set_action("dly_ping", function(x) engine.dlyPing(x - 1) end)

  params:add_group("fxbox_reverb", "REVERB", 4)
  interruptor("rev_on", "reverb", "revOn")
  control("rev_tam", "tamaño", "revSize", cs(0, 1, "lin", 0.01, 0.7), pct)
  control("rev_amort", "amortiguación", "revDamp", cs(0, 1, "lin", 0.01, 0.4), pct)
  control("rev_mezcla", "mezcla", "revMix", cs(0, 1, "lin", 0.01, 0.3), pct)

  params:add_group("fxbox_eq", "EQ", 5)
  interruptor("eq_on", "ecualizador", "eqOn")
  control("eq_graves", "graves", "eqLow", cs(-15, 15, "lin", 0.5, 0), db)
  control("eq_frec", "frecuencia medios", "eqMidFreq", cs(200, 5000, "exp", 0, 1000), hz)
  control("eq_medios", "medios", "eqMid", cs(-15, 15, "lin", 0.5, 0), db)
  control("eq_agudos", "agudos", "eqHigh", cs(-15, 15, "lin", 0.5, 0), db)
end

-- ===========================================================================
-- páginas: nombre, interruptor que mueve K2, parámetros de E2 y E3
-- ===========================================================================
local PAGINAS = {
  { nombre = "NIVELES", e2 = "entrada", e3 = "salida" },
  { nombre = "CINTA", e2 = "posicion", e3 = "avance", k2 = elegir_cinta },
  { nombre = "GRANOS", e2 = "granos", e3 = "densidad", k2 = saltar },
  { nombre = "GRANOS 2", e2 = "tamano", e3 = "dispersion" },
  { nombre = "TONO", e2 = "tono", e3 = "variacion" },
  { nombre = "ESPACIO", e2 = "apertura", e3 = "reversa" },
  { nombre = "DRIVE", on = "drv_on", e2 = "drv_cant", e3 = "drv_tono" },
  { nombre = "MOD", on = "mod_on", e2 = "mod_vel", e3 = "mod_prof" },
  { nombre = "DELAY", on = "dly_on",
    e2 = function() return params:get("dly_sync") == 1 and "dly_tiempo" or "dly_sync" end,
    e3 = "dly_fb" },
  { nombre = "DELAY 2", on = "dly_on", e2 = "dly_tono", e3 = "dly_mezcla" },
  { nombre = "REVERB", on = "rev_on", e2 = "rev_tam", e3 = "rev_mezcla" },
  { nombre = "EQ", on = "eq_on", e2 = "eq_graves", e3 = "eq_agudos" },
  { nombre = "EQ 2", on = "eq_on", e2 = "eq_frec", e3 = "eq_medios" },
}

-- módulos de la cadena, para la línea de abajo
local CADENA = {
  { "DRV", "drv_on" }, { "MOD", "mod_on" }, { "DLY", "dly_on" },
  { "REV", "rev_on" }, { "EQ", "eq_on" },
}

local function id_param(x)
  return type(x) == "function" and x() or x
end

-- ===========================================================================
-- norns
-- ===========================================================================
function init()
  agregar_parametros()
  params:read()
  params:bang()

  local p = poll.set("pos")
  p.time = 1 / 20
  p.callback = function(v) pos = v end
  p:start()

  local pl = poll.set("amp_out_l")
  pl.time = 1 / 20
  pl.callback = function(v) nivel_l = v end
  pl:start()
  local pr = poll.set("amp_out_r")
  pr.time = 1 / 20
  pr.callback = function(v) nivel_r = v end
  pr:start()

  -- el delay sincronizado sigue al tempo de norns
  clock.run(function()
    local tempo = clock.get_tempo()
    while true do
      clock.sleep(0.25)
      if clock.get_tempo() ~= tempo then
        tempo = clock.get_tempo()
        aplicar_delay()
      end
    end
  end)

  clock.run(function()
    while true do
      clock.sleep(1 / 20)
      table.remove(nivel, 1)
      table.insert(nivel, math.max(nivel_l, nivel_r))
      redraw()
    end
  end)
end

function enc(n, d)
  if n == 1 then
    pagina = util.clamp(pagina + d, 1, #PAGINAS)
  elseif n == 2 and PAGINAS[pagina].e2 == "posicion" then
    -- la posición se mueve desde donde va el cabezal, no desde el último salto
    params:set("posicion", util.clamp(pos + d * 0.002, 0, 1))
  elseif n == 2 then
    params:delta(id_param(PAGINAS[pagina].e2), d)
  elseif n == 3 then
    params:delta(id_param(PAGINAS[pagina].e3), d)
  end
  redraw()
end

function key(n, z)
  if z == 0 then return end
  local pg = PAGINAS[pagina]
  if n == 2 then
    if pg.on then
      params:set(pg.on, params:get(pg.on) == 2 and 1 or 2)
    elseif pg.k2 then
      pg.k2()
    end
  elseif n == 3 then
    params:set("congelar", congelada and 1 or 2)
  end
  redraw()
end

local function texto_param(id)
  return params:string(id)
end

local function nombre_param(id)
  local p = params:lookup_param(id)
  return p and p.name or id
end

function redraw()
  screen.clear()
  screen.font_face(1)
  screen.font_size(8)
  local pg = PAGINAS[pagina]

  -- arriba: la página y si su efecto está encendido
  screen.level(15)
  screen.move(0, 7)
  screen.text(pg.nombre)
  screen.level(3)
  screen.text(" " .. pagina .. "/" .. #PAGINAS)
  if pg.on then
    local on = params:get(pg.on) == 2
    screen.level(on and 15 or 3)
    screen.move(128, 7)
    screen.text_right(on and "ON" or "off")
  end

  -- la cinta: nombre, duración y cabezal
  screen.level(congelada and 15 or 5)
  screen.move(0, 17)
  local nom = nombre_cinta
  if dur_cinta == 0 then
    -- sin cinta: decir cómo elegir una
    screen.level(pg.nombre == "CINTA" and 15 or 5)
    nom = pg.nombre == "CINTA" and "K2: elegir cinta" or (nom .. " (CINTA > K2)")
  elseif #nom > 18 then nom = nom:sub(1, 17) .. "~" end
  screen.text(nom)
  screen.move(128, 17)
  screen.text_right(dur_cinta > 0 and (minutos(pos * dur_cinta) .. "/" .. minutos(dur_cinta)) or "")
  screen.level(2)
  screen.rect(0, 20, 128, 3)
  screen.stroke()
  if dur_cinta > 0 then
    -- la zona de donde salen los granos (dispersión)
    local disp = params:get("dispersion") / dur_cinta
    local x0 = math.floor((pos - disp) * 127)
    local ancho = math.max(1, math.floor(disp * 2 * 127))
    screen.level(4)
    screen.rect(x0, 20, ancho, 3)
    screen.fill()
    screen.level(15)
    screen.rect(math.floor(pos * 127), 18, 1, 7)
    screen.fill()
  end

  -- osciloscopio: el nivel de salida en el tiempo
  for i = 1, HISTORIA do
    local h = math.min(14, math.floor(nivel[i] * 20 + 0.5))
    if h > 0 then
      screen.level(i == HISTORIA and 15 or 6)
      screen.rect((i - 1) * 2, 34 - h / 2, 1, math.max(1, h))
      screen.fill()
    end
  end

  -- E2 y E3
  local id2, id3 = id_param(pg.e2), id_param(pg.e3)
  screen.level(4)
  screen.move(0, 47)
  screen.text(nombre_param(id2))
  screen.move(128, 47)
  screen.text_right(nombre_param(id3))
  screen.level(15)
  screen.move(0, 55)
  screen.text(texto_param(id2))
  screen.move(128, 55)
  screen.text_right(texto_param(id3))

  -- abajo: la cadena de efectos
  local x = 0
  for _, m in ipairs(CADENA) do
    local on = params:get(m[2]) == 2
    screen.level(on and 15 or 2)
    screen.move(x, 63)
    screen.text(m[1])
    x = x + 22
  end
  screen.level(congelada and 15 or 2)
  screen.move(128, 63)
  screen.text_right(congelada and "CONG." or "")

  screen.update()
end

function cleanup()
  params:write()
end
