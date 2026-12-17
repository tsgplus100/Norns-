-- GRINDPUT 1.0
-- grind de grano: el audio
-- que entra al norns se vuelve
-- CC por MIDI
--
-- pensado para feedback:
-- los ataques, la intensidad,
-- el brillo o el tono mueven
-- parámetros de otra máquina
-- (por ej. la velocidad de un
-- sample granular en el
-- Blackbox)
--
-- 4 carriles: A B C D
-- cada uno escucha una señal
-- y manda su propio CC
--
-- E1 cambia de página
-- E2 / E3 los dos parámetros
--   de esa página
-- K2 siguiente carril
-- K3 LEARN: manda solo el CC
--   de este carril, moviéndose,
--   y calla a los demás 3 s.
--   pon el Blackbox en learn
--   y aprieta K3
-- K3 largo: solo del carril
--   on/off
--
-- en la página LEARN todo se
-- calla y E2 mueve el CC del
-- carril a mano
--
-- señales:
-- nivel   qué tan fuerte suena
-- graves  energía bajo 250 Hz
-- medios  energía en 1.2 kHz
-- agudos  energía sobre 4 kHz
-- brillo  centro del espectro
-- ruido   ruido (alto) o tono
--         limpio (bajo)
-- tono    la nota que suena
--
-- modos:
-- azar      cada ataque, un CC
--           al azar
-- seguir    el CC sigue a la
--           señal, con ataque
--           y caída
-- golpe     cada ataque, CC al
--           máximo un rato
-- alterna   cada ataque cambia
--           entre mín y máx
-- densidad  cuántos ataques
--           por segundo
--
-- brillo, ruido, graves, medios
-- y agudos necesitan el motor
-- Engine_Grindput (en lib/).
-- la primera vez: SYSTEM >
-- RESTART después de copiarlo
--
-- más opciones en
-- PARAMETERS > GRINDPUT

engine.name = "Grindput"

local NUM = 4
local LETRAS = { "A", "B", "C", "D" }
local ENTRADAS = { "izq", "der", "izq+der" }
local SENALES = { "nivel", "graves", "medios", "agudos", "brillo", "ruido", "tono" }
local MODOS = { "apagado", "azar", "seguir", "golpe", "alterna", "densidad" }
local CURVAS = { "lineal", "exp", "log", "S" }

-- detección de golpes (en la escala 0..1 de cada señal)
local SALTO = 0.12      -- un salto así de rápido sobre el promedio es golpe
                        -- aunque no haya bajado del umbral (≈ 7 dB en nivel)
local REARME = 0.05     -- cuánto tiene que bajar del umbral para rearmarse
local LENTO = 0.3       -- segundos del promedio lento
local TONO_MIN_DB = -45 -- bajo este nivel el tono no se cree

-- ===========================================================================
-- cada señal en una escala de 0 a 1, y de vuelta a texto
-- ===========================================================================
local function clamp(x, a, b)
  if x < a then return a elseif x > b then return b end
  return x
end

local function a_db(a)
  return 20 * math.log(math.max(a, 0.00001), 10)
end

local NOTAS = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }
local function nombre_nota(n)
  n = math.floor(n + 0.5)
  return NOTAS[n % 12 + 1] .. (n // 12 - 1)
end

local ESCALAS = {
  -- de -60 a 0 dB
  db = {
    norm = function(a) return clamp((a_db(a) + 60) / 60, 0, 1) end,
    texto = function(u) return string.format("%d dB", math.floor(u * 60 - 60 + 0.5)) end,
  },
  -- de 100 Hz a 10 kHz, en escala logarítmica
  hz = {
    norm = function(hz)
      if hz <= 0 then return 0 end
      return clamp(math.log(hz / 100) / math.log(100), 0, 1)
    end,
    texto = function(u)
      local hz = 100 * 100 ^ u
      if hz >= 1000 then return string.format("%.1fk", hz / 1000) end
      return string.format("%d Hz", math.floor(hz + 0.5))
    end,
  },
  -- planitud espectral: 0 tono puro, ~0.6 ruido blanco
  ruido = {
    norm = function(f) return clamp(f / 0.6, 0, 1) end,
    texto = function(u) return string.format("%d%%", math.floor(u * 100 + 0.5)) end,
  },
  -- de C1 (24) a C7 (96)
  nota = {
    norm = function(n) return clamp((n - 24) / 72, 0, 1) end,
    texto = function(u) return nombre_nota(24 + u * 72) end,
  },
}

local ESCALA_DE = {
  nivel = "db", graves = "db", medios = "db", agudos = "db",
  brillo = "hz", ruido = "ruido", tono = "nota",
}

-- lo último que llegó de cada entrada (1 izq, 2 der)
local crudo = {}
for c = 1, 2 do
  crudo[c] = { nivel = 0, graves = 0, medios = 0, agudos = 0,
    brillo = 0, ruido = 0, tono = 0 }
end

local hay_motor = false

-- la señal de un lado, de 0 a 1 (nil si es tono y no hay nota clara)
local function senal_lado(nombre, c)
  local v = crudo[c][nombre]
  if nombre == "tono" then
    if v < 20 or a_db(crudo[c].nivel) < TONO_MIN_DB then return nil end
    return ESCALAS.nota.norm(69 + 12 * math.log(v / 440, 2))
  end
  return ESCALAS[ESCALA_DE[nombre]].norm(v)
end

local function senal(nombre, entrada)
  if entrada < 3 then return senal_lado(nombre, entrada) end
  local a, b = senal_lado(nombre, 1), senal_lado(nombre, 2)
  if a == nil then return b end
  if b == nil then return a end
  if nombre == "tono" then
    -- el tono del lado que suena más fuerte
    return crudo[1].nivel >= crudo[2].nivel and a or b
  elseif nombre == "brillo" or nombre == "ruido" then
    return (a + b) / 2
  end
  return math.max(a, b)
end

-- ===========================================================================
-- parámetros
-- ===========================================================================
local function id(i, nombre) return "c" .. i .. "_" .. nombre end

local function senal_de(i) return SENALES[params:get(id(i, "senal"))] end
local function modo_de(i) return MODOS[params:get(id(i, "modo"))] end

local function texto_senal(i, u)
  return ESCALAS[ESCALA_DE[senal_de(i)]].texto(u)
end

-- valores iniciales pensados para empezar a jugar enseguida
local INICIO = {
  { entrada = 3, senal = 1, modo = 2, cc = 1 }, -- ataques -> CC 1 al azar
  { entrada = 3, senal = 1, modo = 3, cc = 2 }, -- nivel -> CC 2
  { entrada = 3, senal = 5, modo = 3, cc = 3 }, -- brillo -> CC 3
  { entrada = 3, senal = 7, modo = 3, cc = 4 }, -- tono -> CC 4
}

local midi_out = nil
local nombres_midi = {}

local function escala01(defecto)
  return controlspec.new(0, 1, "lin", 0, defecto, "", 0.01)
end

local function ms(min, max, defecto)
  return controlspec.new(min, max, "exp", 1, defecto, "ms")
end

local function agregar_parametros()
  params:add_separator("grindput", "GRINDPUT")

  for i = 1, 16 do
    local p = midi.vports[i]
    local nombre = (p and p.name and p.name ~= "none") and p.name or "-"
    nombres_midi[i] = i .. ": " .. nombre
  end
  params:add_option("midi_disp", "salida MIDI", nombres_midi, 1)
  params:set_action("midi_disp", function(v) midi_out = midi.connect(v) end)
  params:add_number("frecuencia", "lecturas por segundo", 10, 100, 50)
  params:add_option("solo_cambios", "mandar solo si cambia", { "no", "sí" }, 2)

  for i = 1, NUM do
    local ini = INICIO[i]
    params:add_separator("carril_" .. i, "CARRIL " .. LETRAS[i])
    params:add_option(id(i, "entrada"), LETRAS[i] .. " entrada", ENTRADAS, ini.entrada)
    params:add_option(id(i, "senal"), LETRAS[i] .. " señal", SENALES, ini.senal)
    params:add_option(id(i, "modo"), LETRAS[i] .. " modo", MODOS, ini.modo)
    params:add_option(id(i, "curva"), LETRAS[i] .. " curva", CURVAS, 1)
    params:add_number(id(i, "cc"), LETRAS[i] .. " CC", 0, 127, ini.cc)
    params:add_number(id(i, "canal"), LETRAS[i] .. " canal MIDI", 1, 16, 1)
    params:add_number(id(i, "min"), LETRAS[i] .. " mínimo", 0, 127, 0)
    params:add_number(id(i, "max"), LETRAS[i] .. " máximo", 0, 127, 127)

    -- estos tres se muestran en la unidad de la señal (dB, Hz, nota...)
    local function en_unidad(p) return texto_senal(i, p:get()) end
    params:add_control(id(i, "desde"), LETRAS[i] .. " rango desde", escala01(0.25), en_unidad)
    params:add_control(id(i, "hasta"), LETRAS[i] .. " rango hasta", escala01(0.9), en_unidad)
    params:add_control(id(i, "umbral"), LETRAS[i] .. " umbral", escala01(0.5), en_unidad)

    params:add_control(id(i, "ataque"), LETRAS[i] .. " ataque", ms(1, 5000, 20))
    params:add_control(id(i, "caida"), LETRAS[i] .. " caída", ms(1, 10000, 300))
    params:add_control(id(i, "espera"), LETRAS[i] .. " espera entre golpes", ms(10, 5000, 80))
    params:add_control(id(i, "retencion"), LETRAS[i] .. " duración golpe", ms(5, 5000, 100))
    params:add_control(id(i, "desliz"), LETRAS[i] .. " desliz", controlspec.new(0, 10000, "lin", 1, 0, "ms", 0.005))
    params:add_control(id(i, "dens_max"), LETRAS[i] .. " densidad máx",
      controlspec.new(0.5, 30, "exp", 0.1, 8, "/s"))
    params:add_control(id(i, "ventana"), LETRAS[i] .. " ventana densidad",
      controlspec.new(0.2, 10, "exp", 0.1, 1.5, "s"))
  end
end

-- ===========================================================================
-- páginas: E1 elige la página; E2 y E3 cambian sus dos parámetros.
-- cada página dice en qué modos tiene sentido (nil = en todos)
-- ===========================================================================
local EVENTOS = { golpe = true, azar = true, alterna = true, densidad = true }
local ACTIVOS = { seguir = true, golpe = true, azar = true, alterna = true, densidad = true }

local PAGINAS = {
  { nombre = "FUENTE", e2 = "entrada", e3 = "senal" },
  { nombre = "MODO",   e2 = "modo",    e3 = "curva" },
  { nombre = "MIDI",   e2 = "cc",      e3 = "canal" },
  { nombre = "SALIDA", e2 = "min",     e3 = "max",       modos = ACTIVOS },
  { nombre = "RANGO",  e2 = "desde",   e3 = "hasta",     modos = { seguir = true } },
  { nombre = "TIEMPO", e2 = "ataque",  e3 = "caida",     modos = { seguir = true } },
  { nombre = "UMBRAL", e2 = "umbral",  e3 = "espera",    modos = EVENTOS },
  { nombre = "GOLPE",  e2 = "retencion", e3 = "desliz",  modos = { golpe = true } },
  { nombre = "DESLIZ", e2 = "desliz",  modos = { seguir = true, azar = true, alterna = true, densidad = true } },
  { nombre = "DENSID.", e2 = "dens_max", e3 = "ventana", modos = { densidad = true } },
  { nombre = "LEARN",  e2 = "manual",  e3 = "cc",        learn = true },
  { nombre = "GLOBAL", e2 = "midi_disp", e3 = "frecuencia", global = true },
}

local ETIQUETAS = {
  entrada = "", senal = "", modo = "", curva = "", cc = "CC", canal = "ch",
  min = "mín", max = "máx", desde = "de", hasta = "a", ataque = "atq",
  caida = "caída", umbral = "umbral", espera = "esp", retencion = "dura",
  desliz = "desliz", manual = "valor", dens_max = "máx",
  ventana = "vent", midi_disp = "", frecuencia = "lect/s",
}

local carril = 1
local pagina = 1     -- índice dentro de las páginas visibles
local solo = 0       -- 0 = todos mandan; si no, solo ese carril

-- LEARN: mientras se aprende, los carriles no mandan nada solos
local callar_hasta = 0     -- K3 calla a todos hasta este momento
local manual = { 64, 64, 64, 64 } -- el valor que mueve E2 en LEARN
local LEARN_SEGUNDOS = 3

local function paginas_visibles()
  local modo = modo_de(carril)
  local lista = {}
  for _, pg in ipairs(PAGINAS) do
    if pg.modos == nil or pg.modos[modo] then table.insert(lista, pg) end
  end
  return lista
end

local function id_pagina(pg, cual)
  local nombre = pg[cual]
  if nombre == nil then return nil end
  if nombre == "manual" then return "manual" end -- no es un parámetro
  return pg.global and nombre or id(carril, nombre)
end

-- ===========================================================================
-- el corazón: de la señal al CC
-- ===========================================================================
local estado = {}
for i = 1, NUM do
  estado[i] = {
    env = 0,          -- seguidor de la señal (modo seguir)
    lento = 0,        -- promedio lento, para detectar saltos
    armado = true,
    ultimo = -100,    -- cuándo fue el último golpe
    hasta_t = 0,      -- hasta cuándo dura el golpe
    x = 0,            -- valor 0..1 antes de la curva
    sal = 0,          -- valor 0..1 después del desliz
    enviado = -1,     -- último CC mandado
    dens = 0,
    destello = 0,     -- para dibujar los golpes
    u = nil,          -- la señal ahora (para la pantalla)
  }
end

-- ¿estamos en modo learn? (página LEARN o justo después de K3)
local function aprendiendo(ahora)
  if ahora < callar_hasta then return true end
  local lista = paginas_visibles()
  local pg = lista[clamp(pagina, 1, #lista)]
  return pg ~= nil and pg.learn == true
end

local function mandar(i, valor)
  if midi_out then
    midi_out:cc(params:get(id(i, "cc")), valor, params:get(id(i, "canal")))
  end
  estado[i].enviado = valor
end

-- K3: el CC del carril se mueve solo un momento, para que el
-- Blackbox (u otra máquina en learn) lo reconozca. los demás callan.
local function disparar_learn(i)
  callar_hasta = util.time() + LEARN_SEGUNDOS
  estado[i].destello = 1
  clock.run(function()
    local valores = { 0, 32, 64, 96, 127, 96, 64, 32, 0, manual[i] }
    for _, v in ipairs(valores) do
      mandar(i, v)
      clock.sleep(0.04)
    end
  end)
end

local function curva(x, c)
  if c == 2 then return x * x
  elseif c == 3 then return 1 - (1 - x) * (1 - x)
  elseif c == 4 then return x * x * (3 - 2 * x)
  end
  return x
end

local function coef(dt, ms_tau)
  if ms_tau <= 0 then return 1 end
  return 1 - math.exp(-dt / (ms_tau / 1000))
end

local function disparar(i, ahora)
  local st = estado[i]
  local modo = modo_de(i)
  st.destello = 1
  if modo == "golpe" then
    st.hasta_t = ahora + params:get(id(i, "retencion")) / 1000
  elseif modo == "azar" then
    st.x = math.random()
  elseif modo == "alterna" then
    st.x = st.x < 0.5 and 1 or 0
  elseif modo == "densidad" then
    st.dens = st.dens + 1
  end
end

local function procesar(i, dt, ahora)
  local st = estado[i]
  local modo = modo_de(i)
  if modo == "apagado" then st.u = nil return end

  local u = senal(senal_de(i), params:get(id(i, "entrada")))
  st.u = u

  if modo == "seguir" then
    if u ~= nil then
      local desde, hasta = params:get(id(i, "desde")), params:get(id(i, "hasta"))
      local objetivo
      if hasta > desde then
        objetivo = clamp((u - desde) / (hasta - desde), 0, 1)
      elseif hasta < desde then
        -- rango al revés: invierte
        objetivo = 1 - clamp((u - hasta) / (desde - hasta), 0, 1)
      else
        objetivo = u >= desde and 1 or 0
      end
      local tau = objetivo > st.env and params:get(id(i, "ataque")) or params:get(id(i, "caida"))
      st.env = st.env + (objetivo - st.env) * coef(dt, tau)
    end
    st.x = st.env
  else
    -- modos de golpes: buscamos cruces del umbral y saltos bruscos
    if u ~= nil then
      local umbral = params:get(id(i, "umbral"))
      local cruce = st.armado and u > umbral
      local salto = u > umbral and (u - st.lento) > SALTO
      if cruce then st.armado = false end
      if u < umbral - REARME then st.armado = true end
      if (cruce or salto) and (ahora - st.ultimo) >= params:get(id(i, "espera")) / 1000 then
        st.ultimo = ahora
        st.lento = u
        disparar(i, ahora)
      end
      st.lento = st.lento + (u - st.lento) * coef(dt, LENTO * 1000)
    else
      st.armado = true
    end
    if modo == "golpe" then
      st.x = ahora < st.hasta_t and 1 or 0
    elseif modo == "densidad" then
      local ventana = params:get(id(i, "ventana"))
      st.dens = st.dens * math.exp(-dt / ventana)
      st.x = clamp((st.dens / ventana) / params:get(id(i, "dens_max")), 0, 1)
    end
  end

  local y = curva(st.x, params:get(id(i, "curva")))
  st.sal = st.sal + (y - st.sal) * coef(dt, params:get(id(i, "desliz")))

  local mn, mx = params:get(id(i, "min")), params:get(id(i, "max"))
  local valor = math.floor(mn + st.sal * (mx - mn) + 0.5)
  if solo ~= 0 and solo ~= i then return end
  if aprendiendo(ahora) then return end
  if valor ~= st.enviado or params:get("solo_cambios") == 1 then
    mandar(i, valor)
  end
end

-- ===========================================================================
-- polls: lo que llega del norns y del motor
-- ===========================================================================
local polls = {}

local function escuchar(nombre, fn)
  local ok, p = pcall(poll.set, nombre, fn)
  if ok and p then
    table.insert(polls, p)
    return true
  end
  return false
end

local function iniciar_polls()
  audio.pitch_on()
  local lados = { "l", "r" }
  for c, lado in ipairs(lados) do
    escuchar("amp_in_" .. lado, function(v) crudo[c].nivel = v end)
    escuchar("pitch_in_" .. lado, function(v) crudo[c].tono = v end)
  end
  hay_motor = true
  for c, lado in ipairs(lados) do
    for _, s in ipairs({ "brillo", "ruido", "graves", "medios", "agudos" }) do
      if not escuchar(s .. "_" .. lado, function(v)
        if v == v then crudo[c][s] = v end -- descarta NaN
      end) then
        hay_motor = false
      end
    end
  end
end

local function ajustar_polls()
  local t = 1 / params:get("frecuencia")
  for _, p in ipairs(polls) do
    p.time = t
    p:start()
  end
end

-- ===========================================================================
-- norns
-- ===========================================================================
local reloj, pantalla
local antes = 0

function init()
  agregar_parametros()
  params:default()
  params:bang()
  midi_out = midi.connect(params:get("midi_disp"))

  iniciar_polls()
  ajustar_polls()

  antes = util.time()
  reloj = metro.init(function()
    local ahora = util.time()
    local dt = clamp(ahora - antes, 0.001, 0.5)
    antes = ahora
    for i = 1, NUM do procesar(i, dt, ahora) end
  end, 1 / params:get("frecuencia"))
  reloj:start()

  params:set_action("frecuencia", function(v)
    reloj.time = 1 / v
    ajustar_polls()
  end)

  pantalla = metro.init(function()
    for i = 1, NUM do
      estado[i].destello = math.max(0, estado[i].destello - 0.15)
    end
    redraw()
  end, 1 / 15)
  pantalla:start()
end

function enc(n, d)
  local lista = paginas_visibles()
  pagina = clamp(pagina, 1, #lista)
  if n == 1 then
    pagina = clamp(pagina + d, 1, #lista)
  else
    local pid = id_pagina(lista[pagina], n == 2 and "e2" or "e3")
    if pid == "manual" then
      manual[carril] = clamp(manual[carril] + d, 0, 127)
      mandar(carril, manual[carril])
    elseif pid then
      local antes_modo = modo_de(carril)
      params:delta(pid, d)
      -- si cambió el modo, quedarse en la misma página (por nombre)
      if modo_de(carril) ~= antes_modo then
        local nombre = lista[pagina].nombre
        for k, pg in ipairs(paginas_visibles()) do
          if pg.nombre == nombre then pagina = k end
        end
      end
    end
  end
  redraw()
end

local k3_desde = 0

function key(n, z)
  if n == 3 then
    -- K3 corto: learn. K3 largo (medio segundo): solo
    if z == 1 then
      k3_desde = util.time()
    elseif util.time() - k3_desde >= 0.5 then
      solo = (solo == carril) and 0 or carril
      -- al cambiar el solo, que todos manden su valor de nuevo
      for i = 1, NUM do estado[i].enviado = -1 end
    else
      disparar_learn(carril)
    end
    redraw()
    return
  end
  if z == 0 then return end
  if n == 2 then
    local nombre = paginas_visibles()[clamp(pagina, 1, #paginas_visibles())].nombre
    carril = carril % NUM + 1
    pagina = 1
    for k, pg in ipairs(paginas_visibles()) do
      if pg.nombre == nombre then pagina = k end
    end
  end
  redraw()
end

local function texto_param(pid, nombre)
  if pid == nil then return "" end
  if pid == "manual" then return "valor " .. manual[carril] end
  local etiqueta = ETIQUETAS[nombre]
  local valor = params:string(pid)
  return etiqueta == "" and valor or (etiqueta .. " " .. valor)
end

local ESPECTRALES = { brillo = true, ruido = true, graves = true, medios = true, agudos = true }

function redraw()
  screen.clear()
  screen.font_face(1)
  screen.font_size(8)

  local lista = paginas_visibles()
  pagina = clamp(pagina, 1, #lista)
  local pg = lista[pagina]

  -- arriba: carril, página y modo
  screen.level(15)
  screen.move(0, 7)
  screen.text(LETRAS[carril] .. " " .. pg.nombre)
  screen.level(3)
  screen.text(" " .. pagina .. "/" .. #lista)
  screen.move(128, 7)
  screen.level(10)
  screen.text_right(modo_de(carril) == "apagado" and "apagado"
    or (senal_de(carril) .. " " .. modo_de(carril)))

  -- los cuatro carriles: barra con el CC que sale
  for i = 1, NUM do
    local st = estado[i]
    local y = 11 + (i - 1) * 7
    local activo = modo_de(i) ~= "apagado" and (solo == 0 or solo == i)
    screen.level(i == carril and 15 or 4)
    screen.move(0, y + 5)
    screen.text(LETRAS[i])
    if solo == i then
      screen.move(6, y + 5)
      screen.text("s")
    end
    screen.level(1)
    screen.rect(12, y, 82, 5)
    screen.stroke()
    if activo and st.enviado >= 0 then
      screen.level(i == carril and 12 or 6)
      screen.rect(12, y, math.floor(st.enviado / 127 * 82 + 0.5), 5)
      screen.fill()
    end
    if st.destello > 0 then
      screen.level(math.floor(st.destello * 15))
      screen.rect(96, y + 1, 3, 3)
      screen.fill()
    end
    screen.level(activo and (i == carril and 15 or 5) or 2)
    screen.move(128, y + 5)
    screen.text_right(params:get(id(i, "cc")) .. ":" .. math.max(st.enviado, 0))
  end

  -- la señal del carril elegido, con sus marcas
  local st = estado[carril]
  local modo = modo_de(carril)
  screen.level(1)
  screen.move(0, 44.5)
  screen.line(128, 44.5)
  screen.stroke()
  if st.u ~= nil then
    screen.level(8)
    screen.rect(0, 43, math.floor(st.u * 128), 3)
    screen.fill()
  end
  local marcas = {}
  if modo == "seguir" then
    marcas = { params:get(id(carril, "desde")), params:get(id(carril, "hasta")) }
  elseif EVENTOS[modo] then
    marcas = { params:get(id(carril, "umbral")) }
  end
  screen.level(15)
  for _, m in ipairs(marcas) do
    screen.rect(math.min(127, math.floor(m * 128)), 40, 1, 9)
    screen.fill()
  end

  -- abajo: lo que mueven E2 y E3 en esta página
  screen.level(15)
  screen.move(0, 56)
  screen.text(texto_param(id_pagina(pg, "e2"), pg.e2))
  screen.move(128, 56)
  screen.text_right(texto_param(id_pagina(pg, "e3"), pg.e3))

  -- y el estado: cuánto vale la señal ahora
  screen.level(4)
  screen.move(0, 64)
  if modo ~= "apagado" and ESPECTRALES[senal_de(carril)] and not hay_motor then
    screen.text("falta el motor: SYSTEM>RESTART")
  elseif modo ~= "apagado" then
    screen.text(senal_de(carril) .. " "
      .. (st.u ~= nil and texto_senal(carril, st.u) or "-"))
  end
  screen.move(128, 64)
  if aprendiendo(util.time()) then
    screen.level(15)
    screen.text_right("LEARN " .. LETRAS[carril])
  else
    screen.level(solo ~= 0 and 15 or 3)
    screen.text_right(solo ~= 0 and ("solo " .. LETRAS[solo]) or "")
  end

  screen.update()
end

function cleanup()
  for _, p in ipairs(polls) do p:stop() end
  if reloj then reloj:stop() end
  if pantalla then pantalla:stop() end
end
