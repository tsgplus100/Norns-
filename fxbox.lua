-- FXBOX 2.1
-- granulador estéreo para drones
-- sobre la entrada de audio
--
-- la entrada se graba sin parar
-- en una memoria de 30 s; los
-- granos leen de ahí, y pasan
-- por phaser, delay y reverb.
--
-- E1 cambia de página
-- E2 / E3 los dos parámetros
--   de esa página
-- K2 la acción de la página
--   (encender un efecto,
--   congelar, destino del LFO)
-- K3 STRETCH on/off, en
--   cualquier página
--
-- STRETCH: la memoria se
-- congela y los granos
-- recorren los últimos N
-- segundos (ventana) tantas
-- veces más lento como diga
-- el estiramiento.
--
-- páginas:
-- NIVELES   seca / granos
-- GRANOS    densidad / tamaño
-- TEXTURA   dispersión / apertura
-- TONO      tono / variación
-- STRETCH   estiramiento /
--           ventana (K2 congelar)
-- PHASER    velocidad / profund.
-- DELAY     tiempo / feedback
-- REVERB    duración / mezcla
-- LFO 1-3   velocidad / profund.
--           (K2 cambia destino)
-- SALIDA    entrada / salida
--
-- MIDI CC: desde el CC 20
-- (se cambia en PARAMETERS >
-- MIDI), en este orden:
-- 20 granos     21 densidad
-- 22 tamaño     23 dispersión
-- 24 estiram.   25 ventana
-- 26 reverb mz. 27 delay mz.
-- 28 seca       29 apertura
-- 30 tono       31 variación
-- 32 phaser vel 33 phaser prof
-- 34 phaser mz. 35 delay tiempo
-- 36 delay fb   37 reverb dur.
-- 38-40 profundidad LFO 1-3
-- 41 STRETCH    42 congelar
-- 43 phaser on  44 delay on
-- 45 reverb on
-- (interruptores: 64+ = on)
-- además, cualquier parámetro
-- se asigna con PARAMETERS >
-- MAP de norns.
--
-- más opciones en PARAMETERS
-- (entrada mono, intervalos,
-- reversa, forma de los LFO...)
--
-- el WAV lo reproduces en el
-- menú TAPE de norns, aparte.
-- baja MONITOR en el mixer si
-- no quieres oír la entrada
-- seca dos veces.
--
-- necesita lib/Engine_FxBox.sc:
-- tras instalar o actualizar,
-- SYSTEM > RESTART.

engine.name = "FxBox"

local VERSION = "2.1"

-- ===========================================================================
-- estado
-- ===========================================================================
local pagina = 1
local rec_pos, grain_pos, window_size = 0, 0, 0.2
local in_l, in_r = 0, 0

-- ===========================================================================
-- envío al motor, con la modulación de los LFO encima
-- ===========================================================================
-- id del parámetro -> comando del motor
local MOTOR = {
  entrada = "inLevel", seca = "dryLevel", salida = "outLevel",
  granos = "gLevel", densidad = "gDensity", tamano = "gSize",
  dispersion = "gJitter", apertura = "gSpread",
  tono = "gPitch", variacion = "gPitchRand", reversa = "gReverse",
  estiramiento = "stretch", ventana = "window",
  ph_vel = "phRate", ph_prof = "phDepth", ph_fb = "phFb", ph_mezcla = "phMix",
  dly_tiempo = "dlyTime", dly_fb = "dlyFb", dly_tono = "dlyTone", dly_mezcla = "dlyMix",
  rev_dur = "revTime", rev_amort = "revDamp", rev_mezcla = "revMix",
}

-- lo que un LFO puede mover: id del parámetro y nombre en pantalla
local DESTINOS = {
  { "granos", "granos" }, { "densidad", "densidad" }, { "tamano", "tamaño" },
  { "dispersion", "dispersión" }, { "apertura", "apertura" },
  { "tono", "tono" }, { "variacion", "variación" },
  { "estiramiento", "estiramiento" }, { "ventana", "ventana" },
  { "ph_vel", "phaser vel." }, { "ph_prof", "phaser prof." }, { "ph_mezcla", "phaser mezcla" },
  { "dly_tiempo", "delay tiempo" }, { "dly_fb", "delay feedback" }, { "dly_mezcla", "delay mezcla" },
  { "rev_dur", "reverb dur." }, { "rev_mezcla", "reverb mezcla" },
}
local NOMBRES_DESTINO = { "ninguno" }
for _, d in ipairs(DESTINOS) do table.insert(NOMBRES_DESTINO, d[2]) end

local LFOS = 3
local FORMAS = { "seno", "triángulo", "deriva", "azar" }
local lfo = {}
for i = 1, LFOS do lfo[i] = { fase = math.random(), valor = 0, azar = 0, previo = 0 } end

local function destino(i)
  local d = params:get("lfo" .. i .. "_destino")
  return d > 1 and DESTINOS[d - 1][1] or nil
end

local function enviar(id)
  local cmd = MOTOR[id]
  if cmd == nil then return end
  local p = params:lookup_param(id)
  local v = p:get()
  local mod = 0
  for i = 1, LFOS do
    if destino(i) == id then
      mod = mod + lfo[i].valor * params:get("lfo" .. i .. "_prof")
    end
  end
  if mod ~= 0 then
    local spec = p.controlspec
    v = spec:map(util.clamp(spec:unmap(v) + mod * 0.5, 0, 1))
  end
  engine[cmd](v)
end

local function avanzar_lfos(dt)
  for i = 1, LFOS do
    local l = lfo[i]
    local fase = l.fase + params:get("lfo" .. i .. "_vel") * dt
    if fase >= 1 then l.previo, l.azar = l.azar, math.random() * 2 - 1 end
    l.fase = fase % 1
    local forma = params:get("lfo" .. i .. "_forma")
    if forma == 1 then
      l.valor = math.sin(l.fase * 2 * math.pi)
    elseif forma == 2 then
      l.valor = 1 - 4 * math.abs(l.fase - 0.5)
    elseif forma == 3 then
      -- deriva: de un valor al azar al siguiente, suave
      local t = (1 - math.cos(l.fase * math.pi)) / 2
      l.valor = l.previo + (l.azar - l.previo) * t
    else
      l.valor = l.azar
    end
  end
end

-- ===========================================================================
-- parámetros
-- ===========================================================================
local function cs(min, max, warp, step, default, unidad, quantum)
  return controlspec.new(min, max, warp, step or 0, default, unidad or "", quantum)
end

local function pct(p) return string.format("%d%%", math.floor(p:get() * 100 + 0.5)) end
local function seg(p)
  local v = p:get()
  return v < 1 and string.format("%d ms", math.floor(v * 1000 + 0.5)) or string.format("%.1f s", v)
end
local function hz(p)
  local v = p:get()
  return v >= 1000 and string.format("%.1f kHz", v / 1000) or string.format("%.2f Hz", v)
end

local function control(id, nombre, spec, formato)
  params:add_control(id, nombre, spec, formato)
  params:set_action(id, function() enviar(id) end)
end

local function opcion(id, nombre, opciones, def, cmd)
  params:add_option(id, nombre, opciones, def)
  params:set_action(id, function(x) engine[cmd](x - 1) end)
end

-- ===========================================================================
-- MIDI: cada CC, desde el "CC inicial", mueve un parámetro en este orden.
-- con un controlador de 8 perillas en CC 20-27 tienes los primeros 8.
-- ===========================================================================
local MIDI_CC = {
  "granos", "densidad", "tamano", "dispersion",
  "estiramiento", "ventana", "rev_mezcla", "dly_mezcla",
  "seca", "apertura", "tono", "variacion",
  "ph_vel", "ph_prof", "ph_mezcla", "dly_tiempo",
  "dly_fb", "rev_dur", "lfo1_prof", "lfo2_prof", "lfo3_prof",
  -- interruptores: 64 o más enciende
  "stretch_on", "congelar", "ph_on", "dly_on", "rev_on",
}
local midi_dispositivo = nil
local aviso, aviso_vida = "", 0   -- el último CC recibido, en pantalla

local function recibir_midi(data)
  local msg = midi.to_msg(data)
  if msg.type ~= "cc" then return end
  local canal = params:get("midi_canal")
  if canal > 1 and msg.ch ~= canal - 1 then return end
  local id = MIDI_CC[msg.cc - params:get("midi_cc") + 1]
  if id == nil then return end
  local p = params:lookup_param(id)
  if p.controlspec then
    params:set_raw(id, msg.val / 127)
  elseif params:get("midi_botones") == 1 then
    -- mantener: encendido mientras el CC esté en 64 o más
    params:set(id, msg.val >= 64 and 2 or 1)
  elseif msg.val >= 64 then
    -- alternar: cada pulsación cambia el estado
    params:set(id, params:get(id) == 2 and 1 or 2)
  end
  aviso = "CC" .. msg.cc .. " " .. p.name .. " " .. params:string(id)
  aviso_vida = 1.5
end

local function conectar_midi(n)
  if midi_dispositivo then midi_dispositivo.event = nil end
  midi_dispositivo = midi.connect(n)
  midi_dispositivo.event = recibir_midi
end

local function agregar_midi()
  local nombres = {}
  for i = 1, 16 do
    local v = midi.vports[i]
    nombres[i] = i .. ": " .. ((v and v.name) or "-")
  end
  params:add_group("fxbox_midi", "MIDI", 4)
  params:add_option("midi_disp", "dispositivo", nombres, 1)
  params:set_action("midi_disp", conectar_midi)
  local canales = { "todos" }
  for i = 1, 16 do canales[i + 1] = tostring(i) end
  params:add_option("midi_canal", "canal", canales, 1)
  params:add_number("midi_cc", "CC inicial", 0, 127 - #MIDI_CC + 1, 20)
  params:add_option("midi_botones", "interruptores", { "mantener", "alternar" }, 1)
end

local function agregar_parametros()
  params:add_separator("fxbox_titulo", "FXBOX " .. VERSION)

  params:add_group("fxbox_niveles", "NIVELES", 5)
  control("entrada", "entrada", cs(0, 2, "lin", 0.01, 1), pct)
  opcion("mono", "entrada mono (izq.)", { "no", "sí" }, 1, "inMono")
  control("seca", "seca", cs(0, 1, "lin", 0.01, 1), pct)
  control("granos", "granos", cs(0, 1.5, "lin", 0.01, 0.8), pct)
  control("salida", "salida", cs(0, 2, "lin", 0.01, 1), pct)

  params:add_group("fxbox_granos", "GRANOS", 8)
  control("densidad", "densidad", cs(0.5, 40, "exp", 0, 8, "Hz"),
    function(p) return string.format("%.1f /s", p:get()) end)
  control("tamano", "tamaño", cs(0.02, 2, "exp", 0, 0.6), seg)
  control("dispersion", "dispersión", cs(0, 8, "lin", 0.01, 0.3), seg)
  control("apertura", "apertura", cs(0, 1, "lin", 0.01, 0.5), pct)
  control("tono", "tono", cs(-24, 24, "lin", 1, 0, "st", 1 / 48),
    function(p) return string.format("%+d st", math.floor(p:get() + 0.5)) end)
  control("variacion", "variación", cs(0, 24, "lin", 0.1, 0),
    function(p) return string.format("%.1f", p:get()) end)
  opcion("intervalos", "intervalos", { "libres", "octavas", "quintas" }, 1, "gScale")
  control("reversa", "granos al revés", cs(0, 1, "lin", 0.01, 0), pct)

  params:add_group("fxbox_stretch", "STRETCH", 4)
  opcion("stretch_on", "stretch", { "apagado", "encendido" }, 1, "stretchOn")
  control("estiramiento", "estiramiento", cs(1, 64, "exp", 0, 8),
    function(p) return string.format("x%.1f", p:get()) end)
  control("ventana", "ventana", cs(0.5, 28, "exp", 0, 6), seg)
  opcion("congelar", "congelar", { "no", "sí" }, 1, "freeze")

  params:add_group("fxbox_phaser", "PHASER", 5)
  opcion("ph_on", "phaser", { "apagado", "encendido" }, 1, "phOn")
  control("ph_vel", "velocidad", cs(0.01, 4, "exp", 0, 0.1, "Hz"), hz)
  control("ph_prof", "profundidad", cs(0, 1, "lin", 0.01, 0.7), pct)
  control("ph_fb", "feedback", cs(0, 0.9, "lin", 0.01, 0.5), pct)
  control("ph_mezcla", "mezcla", cs(0, 1, "lin", 0.01, 0.6), pct)

  params:add_group("fxbox_delay", "DELAY", 6)
  opcion("dly_on", "delay", { "apagado", "encendido" }, 1, "dlyOn")
  control("dly_tiempo", "tiempo", cs(0.02, 4, "exp", 0, 0.6), seg)
  control("dly_fb", "feedback", cs(0, 1, "lin", 0.01, 0.5), pct)
  control("dly_tono", "tono", cs(300, 12000, "exp", 0, 3500), hz)
  control("dly_mezcla", "mezcla", cs(0, 1, "lin", 0.01, 0.3), pct)
  opcion("dly_ping", "ping-pong", { "no", "sí" }, 2, "dlyPing")

  params:add_group("fxbox_reverb", "REVERB", 4)
  opcion("rev_on", "reverb", { "apagado", "encendido" }, 2, "revOn")
  control("rev_dur", "duración", cs(1, 60, "exp", 0, 8), seg)
  control("rev_amort", "amortiguación", cs(0, 1, "lin", 0.01, 0.5), pct)
  control("rev_mezcla", "mezcla", cs(0, 1, "lin", 0.01, 0.35), pct)

  for i = 1, LFOS do
    params:add_group("fxbox_lfo" .. i, "LFO " .. i, 4)
    params:add_option("lfo" .. i .. "_destino", "destino", NOMBRES_DESTINO, 1)
    params:set_action("lfo" .. i .. "_destino", function()
      -- al cambiar de destino, todo vuelve a su valor sin modular
      for _, d in ipairs(DESTINOS) do enviar(d[1]) end
    end)
    params:add_option("lfo" .. i .. "_forma", "forma", FORMAS, i == 3 and 3 or 1)
    params:add_control("lfo" .. i .. "_vel", "velocidad",
      cs(0.005, 5, "exp", 0, ({ 0.05, 0.13, 0.02 })[i], "Hz"), hz)
    params:add_control("lfo" .. i .. "_prof", "profundidad", cs(0, 1, "lin", 0.01, 0.3), pct)
  end

  agregar_midi()
end

-- ===========================================================================
-- páginas
-- ===========================================================================
local function alternar(id)
  return function() params:set(id, params:get(id) == 2 and 1 or 2) end
end

local function cambiar_destino(i)
  return function()
    local id = "lfo" .. i .. "_destino"
    params:set(id, params:get(id) % #NOMBRES_DESTINO + 1)
  end
end

local PAGINAS = {
  { nombre = "NIVELES", e2 = "seca", e3 = "granos" },
  { nombre = "GRANOS", e2 = "densidad", e3 = "tamano" },
  { nombre = "TEXTURA", e2 = "dispersion", e3 = "apertura" },
  { nombre = "TONO", e2 = "tono", e3 = "variacion" },
  { nombre = "STRETCH", e2 = "estiramiento", e3 = "ventana",
    k2 = alternar("congelar"), on = "congelar", etiqueta = "CONG." },
  { nombre = "PHASER", e2 = "ph_vel", e3 = "ph_prof", k2 = alternar("ph_on"), on = "ph_on" },
  { nombre = "DELAY", e2 = "dly_tiempo", e3 = "dly_fb", k2 = alternar("dly_on"), on = "dly_on" },
  { nombre = "REVERB", e2 = "rev_dur", e3 = "rev_mezcla", k2 = alternar("rev_on"), on = "rev_on" },
}
for i = 1, LFOS do
  table.insert(PAGINAS, { nombre = "LFO " .. i, e2 = "lfo" .. i .. "_vel", e3 = "lfo" .. i .. "_prof",
    k2 = cambiar_destino(i), lfo = i })
end
table.insert(PAGINAS, { nombre = "SALIDA", e2 = "entrada", e3 = "salida" })

local CADENA = { { "PHA", "ph_on" }, { "DLY", "dly_on" }, { "REV", "rev_on" } }

-- ===========================================================================
-- pantalla: una lluvia tenue de glifos que respira con la entrada,
-- y la memoria como la superficie de un cuenco que vibra
-- ===========================================================================
local GLIFOS = {
  "~", "~", "^", "*", "+", ":", ";", "'", "`", ".", ".", "o", "0", "1",
  "/", "\\", "|", "<", ">", "=", "%", "x", "v", "-", "_", "(", ")", "{", "}",
}
local COLUMNAS = 16
local lluvia = {}
local ondas = {}
local t = 0          -- tiempo de la animación
local energia = 0    -- nivel de entrada suavizado (0-1)
local fondo = 0      -- envolvente lenta, para que respire
local destello = 0   -- se enciende en los golpes y se apaga solo

local function glifo() return GLIFOS[math.random(#GLIFOS)] end

local function nueva_columna(c, arriba)
  local col = lluvia[c] or { chars = {} }
  col.x = (c - 1) * 8 + 2
  col.y = arriba and -math.random(0, 40) or math.random(-20, 70)
  col.vel = 0.3 + math.random() * 0.9
  col.largo = math.random(3, 8)
  for k = 1, 8 do col.chars[k] = glifo() end
  lluvia[c] = col
end

for c = 1, COLUMNAS do nueva_columna(c, false) end

-- avanza la animación un cuadro
local function animar(dt)
  t = t + dt
  local nivel = math.min(1, math.max(in_l, in_r) * 3)
  -- golpe: el nivel salta muy por encima de lo que venía sonando
  if nivel > 0.08 and nivel > energia * 1.8 + 0.05 then
    destello = 1
    if #ondas < 4 then table.insert(ondas, { r = 12, vida = 1 }) end
  end
  energia = energia + (nivel - energia) * (nivel > energia and 0.35 or 0.06)
  fondo = fondo + (energia - fondo) * 0.02
  destello = destello * 0.88
  aviso_vida = math.max(0, aviso_vida - dt)

  for c = 1, COLUMNAS do
    local col = lluvia[c]
    col.y = col.y + col.vel * (0.15 + energia * 3 + destello * 2) * dt * 20
    if col.y - col.largo * 8 > 64 then nueva_columna(c, true) end
    if math.random() < 0.03 + energia * 0.4 then
      col.chars[math.random(col.largo)] = glifo()
    end
  end

  for i = #ondas, 1, -1 do
    local o = ondas[i]
    o.r = o.r + 1.5 + energia * 3
    o.vida = o.vida - 0.04
    if o.vida <= 0 then table.remove(ondas, i) end
  end
end

local function dibujar_lluvia()
  local respira = (0.5 + 0.5 * math.sin(t * 0.4)) * (0.4 + fondo * 2)
  for c = 1, COLUMNAS do
    local col = lluvia[c]
    -- las columnas ondulan con la energía, y tiemblan en los golpes
    local dx = math.sin(t * 0.5 + c * 0.7) * energia * 5
      + (math.random() * 2 - 1) * destello * 2
    for k = 0, col.largo - 1 do
      local y = math.floor(col.y - k * 8)
      if y > 0 and y < 72 then
        local brillo = (1 + respira * 2 + destello * 8) * (1 - k / col.largo)
        if k == 0 then brillo = brillo + 1 + energia * 3 end
        brillo = math.floor(math.min(brillo, 10))
        if brillo > 0 then
          screen.level(brillo)
          screen.move(math.floor(col.x + dx * (1 + k * 0.2)), y)
          screen.text(col.chars[k + 1])
        end
      end
    end
  end
end

-- texto con un recorte oscuro detrás, para que se lea sobre la lluvia
local function rotulo(x, y, txt, nivel, derecha)
  local w = screen.text_extents(txt)
  local x0 = derecha and (x - w) or x
  screen.level(0)
  screen.rect(x0 - 1, y - 6, w + 2, 8)
  screen.fill()
  screen.level(nivel)
  screen.move(x, y)
  if derecha then screen.text_right(txt) else screen.text(txt) end
end

-- radio de la superficie del cuenco en el ángulo a
local function radio(a, base)
  return base
    + energia * 3 * (math.sin(3 * a + t * 1.3) + 0.6 * math.sin(5 * a - t * 2.1)
      + 0.3 * math.sin(8 * a + t * 3.7))
    + destello * 2 * math.sin(11 * a + t * 9)
end

local function angulo(f) return f * 2 * math.pi - math.pi / 2 end

local function dibujar_cuenco(stretch, congelada)
  local cx, cy, base = 64, 26, 12
  -- ondas de los golpes
  for _, o in ipairs(ondas) do
    screen.level(math.max(1, math.floor(o.vida * 7)))
    screen.circle(cx, cy, o.r)
    screen.stroke()
  end
  -- el hueco oscuro del cuenco
  screen.level(0)
  screen.circle(cx, cy, base + 4)
  screen.fill()
  -- la superficie que vibra
  local N = 48
  screen.level(math.min(15, 5 + math.floor(energia * 6 + destello * 6)))
  for i = 0, N do
    local a = i / N * 2 * math.pi
    local r = radio(a, base)
    local x, y = cx + math.cos(a) * r, cy + math.sin(a) * r
    if i == 0 then screen.move(x, y) else screen.line(x, y) end
  end
  screen.stroke()
  -- la ventana del stretch, como un borde más grueso
  if stretch then
    screen.level(15)
    local a0, a1 = angulo(rec_pos - window_size), angulo(rec_pos)
    if a1 < a0 then a1 = a1 + 2 * math.pi end
    for i = 0, 16 do
      local a = a0 + (a1 - a0) * i / 16
      local r = radio(a, base) + 2
      local x, y = cx + math.cos(a) * r, cy + math.sin(a) * r
      if i == 0 then screen.move(x, y) else screen.line(x, y) end
    end
    screen.stroke()
  end
  -- cabezal de grabación: una aguja desde el centro
  local a = angulo(rec_pos)
  screen.level((stretch or congelada) and 3 or 12)
  screen.move(cx, cy)
  screen.line(cx + math.cos(a) * radio(a, base), cy + math.sin(a) * radio(a, base))
  screen.stroke()
  -- los granos: un punto que late con la energía
  a = angulo(grain_pos)
  local r = radio(a, base)
  screen.level(15)
  screen.circle(cx + math.cos(a) * r, cy + math.sin(a) * r, 1.5 + energia * 2)
  screen.fill()
end

-- ===========================================================================
-- norns
-- ===========================================================================
local function escuchar(nombre, f)
  local p = poll.set(nombre)
  p.time = 1 / 15
  p.callback = f
  p:start()
end

function init()
  agregar_parametros()
  params:read()
  params:bang()

  escuchar("rec_pos", function(v) rec_pos = v end)
  escuchar("grain_pos", function(v) grain_pos = v end)
  escuchar("window_size", function(v) window_size = v end)
  escuchar("amp_in_l", function(v) in_l = v end)
  escuchar("amp_in_r", function(v) in_r = v end)

  -- los LFO, 30 veces por segundo
  clock.run(function()
    local dt = 1 / 30
    while true do
      clock.sleep(dt)
      avanzar_lfos(dt)
      local hechos = {}
      for i = 1, LFOS do
        local id = destino(i)
        if id and not hechos[id] then
          enviar(id)
          hechos[id] = true
        end
      end
    end
  end)

  clock.run(function()
    while true do
      clock.sleep(1 / 15)
      animar(1 / 15)
      redraw()
    end
  end)
end

function enc(n, d)
  local pg = PAGINAS[pagina]
  if n == 1 then
    pagina = util.clamp(pagina + d, 1, #PAGINAS)
  elseif n == 2 then
    params:delta(pg.e2, d)
  elseif n == 3 then
    params:delta(pg.e3, d)
  end
  redraw()
end

function key(n, z)
  if z == 0 then return end
  local pg = PAGINAS[pagina]
  if n == 2 and pg.k2 then
    pg.k2()
  elseif n == 3 then
    params:set("stretch_on", params:get("stretch_on") == 2 and 1 or 2)
  end
  redraw()
end

function redraw()
  screen.clear()
  screen.font_face(1)
  screen.font_size(8)
  local pg = PAGINAS[pagina]
  local stretch = params:get("stretch_on") == 2
  local congelada = params:get("congelar") == 2

  dibujar_lluvia()
  dibujar_cuenco(stretch, congelada)

  -- arriba: página y estado
  rotulo(1, 7, pg.nombre .. " " .. pagina .. "/" .. #PAGINAS, 15)
  if aviso_vida > 0 then
    rotulo(127, 15, aviso, math.min(15, math.floor(aviso_vida * 12)), true)
  end
  if pg.lfo then
    rotulo(127, 7, "> " .. params:string("lfo" .. pg.lfo .. "_destino"),
      destino(pg.lfo) and 15 or 4, true)
  elseif pg.on then
    local on = params:get(pg.on) == 2
    rotulo(127, 7, on and (pg.etiqueta or "ON") or "off", on and 15 or 4, true)
  end

  -- estado del granulador, a los lados del cuenco
  if stretch then
    rotulo(1, 24, "STRETCH", 15)
    rotulo(1, 32, params:string("estiramiento"), 15)
  else
    rotulo(1, 24, "en vivo", 5)
  end
  if congelada then rotulo(127, 24, "CONG.", 15, true) end

  -- E2 y E3
  rotulo(1, 48, params:lookup_param(pg.e2).name, 5)
  rotulo(127, 48, params:lookup_param(pg.e3).name, 5, true)
  rotulo(1, 56, params:string(pg.e2), 15)
  rotulo(127, 56, params:string(pg.e3), 15, true)

  -- abajo: la cadena de efectos y K3
  local x = 1
  for _, m in ipairs(CADENA) do
    rotulo(x, 64, m[1], params:get(m[2]) == 2 and 15 or 3)
    x = x + 18
  end
  rotulo(127, 64, "K3 stretch", stretch and 15 or 3, true)

  screen.update()
end

function cleanup()
  params:write()
end
