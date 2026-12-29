-- ESPEJO 1.1
-- escucha la entrada de audio,
-- reconoce la nota que suena
-- y responde con un sonido
-- del banco que tenga la
-- misma nota
--
-- dos modos:
-- DISPARO  cada nota dispara
--          un sonido
-- DRONE    cada nota que se
--          sostiene abre una capa
--          que suena en loop y se
--          funde lentamente
--
-- E1 volumen
-- E2 umbral de entrada
-- E3 modo de coincidencia
-- K1 + E3 DISPARO / DRONE
-- K2 escuchar on/off
-- K3 DISPARO: repetir la nota
--    DRONE: apagar las capas
--
-- el banco es una carpeta con
-- archivos de audio que llevan
-- la nota en el nombre:
--   piano_C4.wav
--   cuerda F#2.wav
--   vibra-Bb3.aif
--   60.wav  (60 = C4)
-- (A4 = 440 Hz = 69)
--
-- por defecto lee audio/espejo/
-- para usar otra carpeta elige
-- cualquier archivo de ella en
-- PARAMETERS > ESPEJO > banco
--
-- modos de coincidencia:
-- EXACTA   solo la misma nota
--          en la misma octava
-- OCTAVA   la misma nota en
--          cualquier octava
-- CERCANA  el sonido más cercano,
--          transpuesto a la nota

-- ===========================================================================
-- CONSTANTES
-- ===========================================================================
local BANCO_POR_DEFECTO = _path.audio .. "espejo/"
local EXTENSIONES = { wav = true, aif = true, aiff = true, flac = true }
local NOMBRES = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }
local SEMITONOS = { C = 0, D = 2, E = 4, F = 5, G = 7, A = 9, B = 11 }
local MAX_VOCES = 6        -- las seis voces de softcut
local DUR_MAX = 30         -- segundos máximos que se cargan de cada archivo
local LARGO_BUFFER = 340   -- cada buffer de softcut tiene ~350 s
local SEPARACION = 0.5     -- silencio entre un sonido y el siguiente
local TASA_SOFTCUT = 48000
local PERIODO_POLL = 0.02  -- cada cuánto se lee el tono de entrada
local MIN_ENTRE_DISPAROS = 0.06

local MODOS = { "EXACTA", "OCTAVA", "CERCANA" }
local MODOS_JUEGO = { "DISPARO", "DRONE" }
local REATAQUE = { 0, 1.5, 2, 3, 4 }

-- ===========================================================================
-- ESTADO
-- ===========================================================================
local banco = {}           -- { nota, nombre, buf, inicio, dur, sr }
local sin_nota = 0         -- archivos que no se pudieron leer como nota
local carpeta = BANCO_POR_DEFECTO

local escuchar = true
local amp = { 0, 0 }       -- amplitud de entrada izquierda / derecha
local hz = { 0, 0 }        -- tono de entrada izquierda / derecha
local envolvente = 0       -- seguidor lento de amplitud (para re-ataques)

local sonando = false      -- hay una nota sostenida en la entrada
local disparada = nil      -- la nota detectada que disparó el último sonido
local candidata = nil      -- la nota que se está confirmando
local cuenta = 0           -- lecturas seguidas iguales a la candidata
local ultimo_disparo = 0

local detectada = nil      -- lo que se muestra en pantalla
local cents = 0
local ultima_objetivo = nil
local ultimo_sonido = nil
local ultimo_transp = 0
local mensaje = ""

local voz_siguiente = 0
local midi_out = nil
local midi_nota_activa = nil

local polls = {}
local pantalla
local k1 = false

-- DRONE: capas[v] = { nota, desde, sonido, transp, apagando, hasta }
local capas = {}
local silencio_desde = nil

-- ===========================================================================
-- NOTAS
-- ===========================================================================
local function nombre_nota(n)
  if not n then return "--" end
  return NOMBRES[n % 12 + 1] .. (math.floor(n / 12) - 1)
end

local function hz_a_midi(f)
  return 69 + 12 * math.log(f / 440) / math.log(2)
end

-- saca la nota MIDI del nombre de un archivo:
-- "piano_C4.wav" -> 60, "Bb3.aif" -> 58, "060.wav" -> 60
local function nota_de_nombre(nombre)
  local base = nombre:gsub("%.%w+$", "")
  local nota = nil
  -- la última nota escrita como letra + alteración + octava
  for letra, alt, oct in base:gmatch("([A-Ga-g])([#b]?)(%-?%d+)") do
    local o = tonumber(oct)
    if o and o >= -1 and o <= 9 then
      local n = (o + 1) * 12 + SEMITONOS[letra:upper()]
      if alt == "#" then n = n + 1 elseif alt == "b" then n = n - 1 end
      if n >= 0 and n <= 127 then nota = n end
    end
  end
  if nota then return nota end
  -- si no, un número MIDI: el nombre entero ("60") o al final ("piano_60")
  local num = base:match("^(%d+)$") or base:match("[_%-%s](%d+)$")
  num = tonumber(num)
  if num and num >= 0 and num <= 127 then return num end
  return nil
end

-- ===========================================================================
-- BANCO DE SONIDOS
-- ===========================================================================
local function callar_todo()
  for v = 1, MAX_VOCES do
    softcut.play(v, 0)
    softcut.level(v, 0)
  end
end

local function cargar_banco(dir)
  callar_todo()
  banco = {}
  sin_nota = 0
  carpeta = dir
  softcut.buffer_clear()

  if not util.file_exists(dir) then
    mensaje = "no existe la carpeta"
    return
  end

  local archivos = util.scandir(dir)
  table.sort(archivos)
  local buf, pos = 1, 0
  for _, nombre in ipairs(archivos) do
    local ext = nombre:match("%.(%w+)$")
    if ext and EXTENSIONES[ext:lower()] then
      local nota = nota_de_nombre(nombre)
      if nota then
        local ruta = dir .. nombre
        local _, frames, sr = audio.file_info(ruta)
        if frames and frames > 0 and sr and sr > 0 then
          local dur = math.min(frames / sr, DUR_MAX)
          if pos + dur > LARGO_BUFFER then
            if buf == 1 then
              buf, pos = 2, 0
            else
              mensaje = "banco lleno"
              break
            end
          end
          softcut.buffer_read_mono(ruta, 0, pos, dur, 1, buf)
          table.insert(banco, {
            nota = nota, nombre = nombre, buf = buf,
            inicio = pos, dur = dur, sr = sr,
          })
          pos = pos + dur + SEPARACION
        end
      else
        sin_nota = sin_nota + 1
      end
    end
  end
  table.sort(banco, function(a, b) return a.nota < b.nota end)

  if #banco == 0 then
    mensaje = "banco vacío"
  elseif sin_nota > 0 then
    mensaje = sin_nota .. " sin nota en el nombre"
  else
    mensaje = ""
  end
  print("ESPEJO: " .. #banco .. " sonidos en " .. dir)
end

-- elige un sonido para la nota según el modo de coincidencia.
-- si hay varios igual de buenos (capas, round robin) elige uno al azar
local function buscar(nota)
  local modo = params:get("coincidencia")
  local candidatos, mejor = {}, math.huge
  for _, s in ipairs(banco) do
    local d = nil
    if modo == 1 then
      if s.nota == nota then d = 0 end
    elseif modo == 2 then
      if (s.nota - nota) % 12 == 0 then d = math.abs(s.nota - nota) end
    else
      d = math.abs(s.nota - nota)
    end
    if d then
      if d < mejor then
        mejor = d
        candidatos = { s }
      elseif d == mejor then
        table.insert(candidatos, s)
      end
    end
  end
  if #candidatos == 0 then return nil end
  return candidatos[math.random(#candidatos)]
end

-- ===========================================================================
-- REPRODUCCIÓN
-- ===========================================================================
local function soltar_todo()
  local t = params:get("soltar_tiempo")
  for v = 1, MAX_VOCES do
    softcut.level_slew_time(v, t)
    softcut.level(v, 0)
  end
end

local function midi_tocar(nota, vel)
  if not midi_out or params:get("midi_salida") == 1 then return end
  local ch = params:get("midi_canal")
  if midi_nota_activa then midi_out:note_off(midi_nota_activa, 0, ch) end
  midi_out:note_on(nota, vel, ch)
  midi_nota_activa = nota
end

local function midi_soltar()
  if midi_out and midi_nota_activa then
    midi_out:note_off(midi_nota_activa, 0, params:get("midi_canal"))
  end
  midi_nota_activa = nil
end

local function disparar(nota, nivel_entrada)
  nota = util.clamp(nota, 0, 127)
  ultima_objetivo = nota

  -- dinámica: lo fuerte que entra controla lo fuerte que sale
  local din = params:get("dinamica")
  local fuerza = util.clamp(nivel_entrada / 0.3, 0, 1)
  local nivel = params:get("volumen") * (1 - din + din * fuerza)
  midi_tocar(nota, math.floor(util.clamp(fuerza * 127, 1, 127)))

  local s = buscar(nota)
  if not s then
    ultimo_sonido = nil
    mensaje = "no hay " .. nombre_nota(nota)
    return
  end
  mensaje = ""

  local transp = (params:get("coincidencia") == 3) and (nota - s.nota) or 0
  -- también corrige si el archivo no está a 48 kHz
  local rate = 2 ^ (transp / 12) * s.sr / TASA_SOFTCUT

  voz_siguiente = voz_siguiente % params:get("voces") + 1
  local v = voz_siguiente
  softcut.level_slew_time(v, 0.005)
  softcut.buffer(v, s.buf)
  softcut.loop(v, 0)
  softcut.fade_time(v, 0.005)
  softcut.pan(v, 0)
  softcut.loop_start(v, s.inicio)
  softcut.loop_end(v, s.inicio + s.dur)
  softcut.rate(v, rate)
  softcut.position(v, s.inicio)
  softcut.level(v, nivel)
  softcut.play(v, 1)

  ultimo_sonido = s
  ultimo_transp = transp
end

-- ===========================================================================
-- DRONE
-- ===========================================================================
-- cada capa es una voz de softcut sonando en loop. una nota sostenida
-- el tiempo suficiente abre una capa; si ya hay demasiadas, la más
-- antigua se funde y deja su lugar.

local function es_drone() return params:get("modo") == 2 end

local function midi_on(nota, vel)
  if midi_out and params:get("midi_salida") == 2 then
    midi_out:note_on(nota, vel, params:get("midi_canal"))
  end
end

local function midi_off(nota)
  if midi_out and params:get("midi_salida") == 2 then
    midi_out:note_off(nota, 0, params:get("midi_canal"))
  end
end

-- las capas que suenan, de la más antigua a la más nueva
local function capas_activas()
  local l = {}
  for v = 1, MAX_VOCES do
    if capas[v] and not capas[v].apagando then table.insert(l, v) end
  end
  table.sort(l, function(a, b) return capas[a].desde < capas[b].desde end)
  return l
end

local function apagar_capa(v)
  local c = capas[v]
  if not c or c.apagando then return end
  local t = params:get("caida")
  softcut.level_slew_time(v, t)
  softcut.level(v, 0)
  c.apagando = true
  c.hasta = util.time() + t
  midi_off(c.nota)
end

local function apagar_drone()
  for v = 1, MAX_VOCES do apagar_capa(v) end
end

-- una voz libre, o la que está por terminar de apagarse
local function voz_libre()
  local mejor, fin = nil, math.huge
  for v = 1, MAX_VOCES do
    local c = capas[v]
    if not c then return v end
    if c.apagando and c.hasta < fin then mejor, fin = v, c.hasta end
  end
  return mejor
end

local function drone_nota(nota, nivel_entrada)
  nota = util.clamp(nota, 0, 127)
  ultima_objetivo = nota

  -- si esa nota ya suena, solo se renueva (pasa a ser la más nueva)
  for v = 1, MAX_VOCES do
    local c = capas[v]
    if c and not c.apagando and c.nota == nota then
      c.desde = util.time()
      return
    end
  end

  local s = buscar(nota)
  if not s then
    mensaje = "no hay " .. nombre_nota(nota)
    return
  end
  mensaje = ""

  -- dejar sitio: se funde la capa más antigua
  local activas = capas_activas()
  while #activas >= params:get("capas") do
    apagar_capa(table.remove(activas, 1))
  end

  local v = voz_libre()
  if not v then return end

  local din = params:get("dinamica")
  local fuerza = util.clamp(nivel_entrada / 0.3, 0, 1)
  local nivel = params:get("volumen") * (1 - din + din * fuerza)
    / math.sqrt(params:get("capas"))

  local transp = (params:get("coincidencia") == 3) and (nota - s.nota) or 0
  -- deriva: cada capa un poco desafinada al azar, para que respire
  local deriva = (math.random() * 2 - 1) * params:get("deriva") / 100
  local rate = 2 ^ ((transp + deriva) / 12) * s.sr / TASA_SOFTCUT

  -- el loop salta el ataque del sonido y se cruza en sus bordes
  local ini = s.inicio + s.dur * params:get("inicio_loop")
  local fin = s.inicio + s.dur
  softcut.buffer(v, s.buf)
  softcut.loop(v, 1)
  softcut.loop_start(v, ini)
  softcut.loop_end(v, fin)
  softcut.fade_time(v, math.min(params:get("cruce"), (fin - ini) / 3))
  softcut.rate(v, rate)
  softcut.pan(v, (math.random() * 2 - 1) * params:get("abrir"))
  softcut.position(v, ini)
  softcut.play(v, 1)
  softcut.level_slew_time(v, params:get("ataque"))
  softcut.level(v, nivel)

  capas[v] = { nota = nota, desde = util.time(), sonido = s, transp = transp }
  ultimo_sonido = s
  ultimo_transp = transp
  midi_on(nota, math.floor(util.clamp(fuerza * 127, 1, 127)))
end

-- se llama 15 veces por segundo: libera voces apagadas y
-- funde el drone si la entrada lleva un rato en silencio
local function revisar_capas()
  local ahora = util.time()
  for v = 1, MAX_VOCES do
    local c = capas[v]
    if c and c.apagando and ahora >= c.hasta then
      softcut.play(v, 0)
      capas[v] = nil
    end
  end
  if es_drone() and escuchar and params:get("al_callar") == 2 and silencio_desde
    and ahora - silencio_desde > params:get("espera") then
    apagar_drone()
  end
end

local function reiniciar_modo()
  for _, c in pairs(capas) do
    if not c.apagando then midi_off(c.nota) end
  end
  capas = {}
  callar_todo()
  midi_soltar()
  sonando, disparada, candidata, cuenta = false, nil, nil, 0
  silencio_desde = nil
  mensaje = ""
end

local function aplicar_brillo(fc)
  local abierto = fc >= 17999
  for v = 1, MAX_VOCES do
    softcut.post_filter_dry(v, abierto and 1 or 0)
    softcut.post_filter_lp(v, abierto and 0 or 1)
    softcut.post_filter_fc(v, fc)
    softcut.post_filter_rq(v, 1.4)
  end
end

-- ===========================================================================
-- DETECCIÓN
-- ===========================================================================
local function fin_de_nota()
  sonando = false
  disparada = nil
  candidata, cuenta = nil, 0
  if params:get("soltar") == 2 then soltar_todo() end
  midi_soltar()
end

local function procesar()
  if not escuchar then return end
  local lado = params:get("entrada")
  local a = (lado == 3) and math.max(amp[1], amp[2]) or amp[lado]
  local f = (lado == 3) and ((amp[1] >= amp[2]) and hz[1] or hz[2]) or hz[lado]
  local umbral = params:get("umbral")
  local drone = es_drone()

  -- re-ataque: un golpe nuevo sin silencio entre medio (misma nota repetida)
  local ratio = REATAQUE[params:get("reataque")]
  if not drone and sonando and ratio > 0 and a > umbral and a > envolvente * ratio then
    sonando = false
    disparada = nil
  end
  envolvente = envolvente * 0.85 + a * 0.15

  -- silencio (con histéresis, para que no tartamudee en el borde)
  if a < umbral * 0.6 then
    if drone then
      silencio_desde = silencio_desde or util.time()
    elseif sonando then
      fin_de_nota()
    end
    candidata, cuenta = nil, 0
    return
  end
  if drone then
    if a < umbral then return end
    silencio_desde = nil
  elseif not sonando and a < umbral then
    return
  end
  if not f or f < 20 then return end

  local m = hz_a_midi(f)
  local nota = math.floor(m + 0.5)
  detectada = nota
  cents = math.floor((m - nota) * 100 + 0.5)

  if nota < params:get("nota_min") or nota > params:get("nota_max") then return end

  -- la nota tiene que repetirse unas cuantas lecturas para confirmarse
  if nota == candidata then
    cuenta = cuenta + 1
  else
    candidata, cuenta = nota, 1
  end

  -- DRONE: la nota tiene que sostenerse "fijar" segundos para abrir capa
  if drone then
    local necesarias = math.max(1, math.floor(params:get("fijar") / PERIODO_POLL + 0.5))
    if cuenta == necesarias then
      drone_nota(nota + params:get("transponer"), a)
    end
    return
  end

  if cuenta < params:get("estabilidad") then return end

  local ahora = util.time()
  if ahora - ultimo_disparo < MIN_ENTRE_DISPAROS then return end

  local nueva = (not sonando) or (params:get("seguir") == 2 and nota ~= disparada)
  if nueva then
    sonando = true
    disparada = nota
    ultimo_disparo = ahora
    disparar(nota + params:get("transponer"), a)
  end
end

local function iniciar_polls()
  local nombres = {
    { "amp_in_l", function(x) amp[1] = x end },
    { "amp_in_r", function(x) amp[2] = x end },
    { "pitch_in_l", function(x) hz[1] = x; if params:get("entrada") ~= 2 then procesar() end end },
    { "pitch_in_r", function(x) hz[2] = x; if params:get("entrada") == 2 then procesar() end end },
  }
  for _, p in ipairs(nombres) do
    local pl = poll.set(p[1], p[2])
    pl.time = PERIODO_POLL
    pl:start()
    table.insert(polls, pl)
  end
end

-- ===========================================================================
-- PARÁMETROS
-- ===========================================================================
local function agregar_parametros()
  params:add_separator("ESPEJO")

  params:add_option("modo", "modo", MODOS_JUEGO, 1)
  params:set_action("modo", function() reiniciar_modo() end)

  params:add_file("banco", "banco", BANCO_POR_DEFECTO)
  params:set_action("banco", function(ruta)
    if not ruta or ruta == "" or ruta == "-" or ruta == "cancel" then return end
    local dir = ruta:sub(-1) == "/" and ruta or ruta:match("^(.*/)")
    if dir then cargar_banco(dir) end
  end)
  params:add_trigger("recargar", "recargar banco")
  params:set_action("recargar", function() cargar_banco(carpeta) end)

  params:add_group("ENTRADA", 7)
  params:add_option("entrada", "entrada", { "izquierda", "derecha", "las dos" }, 1)
  params:add_control("umbral", "umbral",
    controlspec.new(0.001, 0.5, "exp", 0, 0.04, ""))
  params:add_number("estabilidad", "estabilidad", 1, 10, 3)
  params:add_number("nota_min", "nota mínima", 0, 127, 28,
    function(p) return nombre_nota(p:get()) end)
  params:add_number("nota_max", "nota máxima", 0, 127, 96,
    function(p) return nombre_nota(p:get()) end)
  params:add_option("seguir", "seguir cambios", { "no", "sí" }, 2)
  params:add_option("reataque", "re-ataque", { "off", "x1.5", "x2", "x3", "x4" }, 3)

  params:add_group("SALIDA", 8)
  params:add_option("coincidencia", "coincidencia", MODOS, 3)
  params:add_number("transponer", "transponer", -36, 36, 0,
    function(p) local x = p:get(); return (x > 0 and "+" or "") .. x .. " st" end)
  params:add_control("volumen", "volumen", controlspec.new(0, 1, "lin", 0, 0.8, ""))
  params:add_control("dinamica", "dinámica", controlspec.new(0, 1, "lin", 0, 0.5, ""))
  params:add_number("voces", "voces", 1, MAX_VOCES, 4)
  params:add_option("soltar", "cortar al callar", { "no", "sí" }, 1)
  params:add_control("soltar_tiempo", "tiempo de corte",
    controlspec.new(0.01, 4, "exp", 0, 0.3, "s"))
  params:add_control("brillo", "brillo",
    controlspec.new(100, 18000, "exp", 0, 18000, "hz"))
  params:set_action("brillo", function(x) aplicar_brillo(x) end)

  params:add_group("DRONE", 10)
  params:add_number("capas", "capas", 1, MAX_VOCES - 1, 3)
  params:add_control("fijar", "tiempo para fijar",
    controlspec.new(0.1, 5, "exp", 0, 0.8, "s"))
  params:add_control("ataque", "ataque",
    controlspec.new(0.05, 20, "exp", 0, 4, "s"))
  params:add_control("caida", "caída",
    controlspec.new(0.05, 30, "exp", 0, 8, "s"))
  params:add_control("inicio_loop", "inicio del loop",
    controlspec.new(0, 0.9, "lin", 0, 0.2, ""))
  params:add_control("cruce", "cruce del loop",
    controlspec.new(0.01, 2, "exp", 0, 0.5, "s"))
  params:add_control("deriva", "deriva",
    controlspec.new(0, 50, "lin", 0, 6, "ct"))
  params:add_control("abrir", "apertura",
    controlspec.new(0, 1, "lin", 0, 0.5, ""))
  params:add_option("al_callar", "al callar", { "sostener", "desvanecer" }, 1)
  params:add_control("espera", "espera antes de fundir",
    controlspec.new(0.5, 60, "exp", 0, 4, "s"))

  params:add_group("MIDI", 3)
  params:add_option("midi_salida", "salida midi", { "off", "on" }, 1)
  params:add_number("midi_dispositivo", "dispositivo", 1, 16, 1)
  params:set_action("midi_dispositivo", function(x) midi_out = midi.connect(x) end)
  params:add_number("midi_canal", "canal", 1, 16, 1)
end

-- ===========================================================================
-- NORNS
-- ===========================================================================
function init()
  util.make_dir(BANCO_POR_DEFECTO)

  softcut.reset()
  audio.level_cut(1)
  for v = 1, MAX_VOCES do
    softcut.enable(v, 1)
    softcut.buffer(v, 1)
    softcut.level(v, 0)
    softcut.pan(v, 0)
    softcut.rec(v, 0)
    softcut.play(v, 0)
    softcut.loop(v, 0)
    softcut.rate(v, 1)
    softcut.fade_time(v, 0.005)
    softcut.level_slew_time(v, 0.005)
    -- softcut.reset() deja en cero las salidas del filtro: abrir la seca
    softcut.post_filter_dry(v, 1)
    softcut.post_filter_lp(v, 0)
    softcut.post_filter_hp(v, 0)
    softcut.post_filter_bp(v, 0)
    softcut.post_filter_br(v, 0)
  end

  agregar_parametros()
  params:bang()
  -- params:bang() no siempre llama al banco si no cambió: cargarlo seguro
  if #banco == 0 then cargar_banco(carpeta) end

  iniciar_polls()

  pantalla = metro.init(function()
    revisar_capas()
    redraw()
  end, 1 / 15)
  pantalla:start()
end

function enc(n, d)
  if n == 1 then
    params:delta("volumen", d)
  elseif n == 2 then
    params:delta("umbral", d)
  elseif n == 3 then
    if k1 then params:delta("modo", d) else params:delta("coincidencia", d) end
  end
end

function key(n, z)
  if n == 1 then k1 = (z == 1) return end
  if z == 0 then return end
  if n == 2 then
    escuchar = not escuchar
    if not escuchar and not es_drone() then fin_de_nota() end
  elseif n == 3 then
    if es_drone() then
      apagar_drone()
    elseif ultima_objetivo then
      disparar(ultima_objetivo, 0.3)
    end
  end
end

function redraw()
  screen.clear()
  screen.aa(0)
  screen.font_face(1)
  screen.font_size(8)

  -- arriba: estado y banco
  screen.level(escuchar and 15 or 3)
  screen.move(0, 8)
  screen.text(escuchar and "ESCUCHANDO" or "EN PAUSA")
  screen.level(4)
  screen.move(128, 8)
  screen.text_right(#banco .. " sonidos")

  -- la nota detectada, grande
  local lado = params:get("entrada")
  local a = (lado == 3) and math.max(amp[1], amp[2]) or amp[lado]
  local umbral = params:get("umbral")
  screen.level((a >= umbral) and 15 or 4)
  screen.font_size(24)
  screen.move(0, 36)
  screen.text(nombre_nota(detectada))
  screen.font_size(8)
  screen.level(6)
  screen.move(0, 46)
  screen.text((cents >= 0 and "+" or "") .. cents .. " ct")

  -- medidor de afinación
  screen.level(2)
  screen.move(70, 22)
  screen.line(128, 22)
  screen.stroke()
  screen.level(6)
  screen.move(99, 19)
  screen.line(99, 25)
  screen.stroke()
  screen.level(15)
  local x = 99 + util.clamp(cents, -50, 50) * 0.56
  screen.rect(x - 1, 19, 2, 6)
  screen.fill()

  -- lo que suena
  screen.level(10)
  screen.move(70, 36)
  screen.text("> " .. nombre_nota(ultima_objetivo))
  screen.level(5)
  screen.move(70, 46)
  local capas_txt = {}
  for _, v in ipairs(capas_activas()) do
    table.insert(capas_txt, nombre_nota(capas[v].nota))
  end
  if es_drone() and #capas_txt > 0 then
    -- las capas que suenan, de la más antigua a la más nueva
    screen.text(table.concat(capas_txt, " "))
  elseif ultimo_sonido then
    local t = ultimo_transp ~= 0 and ((ultimo_transp > 0 and " +" or " ") .. ultimo_transp) or ""
    screen.text(string.sub(ultimo_sonido.nombre, 1, 9) .. t)
  elseif mensaje ~= "" then
    screen.text(mensaje)
  end

  -- DRONE: cuánto falta para fijar la nota que entra
  if es_drone() and candidata then
    local necesarias = math.max(1, math.floor(params:get("fijar") / PERIODO_POLL + 0.5))
    screen.level(3)
    screen.rect(70, 26, math.min(cuenta / necesarias, 1) * 58, 1)
    screen.fill()
  end

  -- medidor de entrada con la marca del umbral
  local escala = function(v) return util.clamp(math.sqrt(v), 0, 1) * 128 end
  screen.level(2)
  screen.rect(0, 52, 128, 3)
  screen.fill()
  screen.level((sonando or #capas_txt > 0) and 15 or 8)
  screen.rect(0, 52, escala(a), 3)
  screen.fill()
  screen.level(15)
  screen.rect(escala(umbral), 50, 1, 7)
  screen.fill()

  -- abajo: modo y volumen
  screen.level(4)
  screen.move(0, 63)
  screen.text((es_drone() and "DRONE " or "") .. MODOS[params:get("coincidencia")])
  screen.move(128, 63)
  screen.text_right("vol " .. math.floor(params:get("volumen") * 100))
  if mensaje ~= "" and ultimo_sonido and not es_drone() then
    screen.move(64, 63)
    screen.text_center(mensaje)
  end

  screen.update()
end

function cleanup()
  for _, p in ipairs(polls) do p:stop() end
  if pantalla then pantalla:stop() end
  reiniciar_modo()
end
