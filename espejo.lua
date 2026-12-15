-- ESPEJO 1.0
-- escucha la entrada de audio,
-- reconoce la nota que suena
-- y responde con un sonido
-- del banco que tenga la
-- misma nota
--
-- E1 volumen
-- E2 umbral de entrada
-- E3 modo de coincidencia
-- K2 escuchar on/off
-- K3 repetir la última nota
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

  -- re-ataque: un golpe nuevo sin silencio entre medio (misma nota repetida)
  local ratio = REATAQUE[params:get("reataque")]
  if sonando and ratio > 0 and a > umbral and a > envolvente * ratio then
    sonando = false
    disparada = nil
  end
  envolvente = envolvente * 0.85 + a * 0.15

  -- silencio (con histéresis, para que no tartamudee en el borde)
  if a < umbral * 0.6 then
    if sonando then fin_de_nota() end
    candidata, cuenta = nil, 0
    return
  end
  if not sonando and a < umbral then return end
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

  params:add_group("SALIDA", 7)
  params:add_option("coincidencia", "coincidencia", MODOS, 3)
  params:add_number("transponer", "transponer", -36, 36, 0,
    function(p) local x = p:get(); return (x > 0 and "+" or "") .. x .. " st" end)
  params:add_control("volumen", "volumen", controlspec.new(0, 1, "lin", 0, 0.8, ""))
  params:add_control("dinamica", "dinámica", controlspec.new(0, 1, "lin", 0, 0.5, ""))
  params:add_number("voces", "voces", 1, MAX_VOCES, 4)
  params:add_option("soltar", "cortar al callar", { "no", "sí" }, 1)
  params:add_control("soltar_tiempo", "tiempo de corte",
    controlspec.new(0.01, 4, "exp", 0, 0.3, "s"))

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

  pantalla = metro.init(function() redraw() end, 1 / 15)
  pantalla:start()
end

function enc(n, d)
  if n == 1 then
    params:delta("volumen", d)
  elseif n == 2 then
    params:delta("umbral", d)
  elseif n == 3 then
    params:delta("coincidencia", d)
  end
end

function key(n, z)
  if z == 0 then return end
  if n == 2 then
    escuchar = not escuchar
    if not escuchar then fin_de_nota() end
  elseif n == 3 and ultima_objetivo then
    disparar(ultima_objetivo, 0.3)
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
  if ultimo_sonido then
    local t = ultimo_transp ~= 0 and ((ultimo_transp > 0 and " +" or " ") .. ultimo_transp) or ""
    screen.text(string.sub(ultimo_sonido.nombre, 1, 9) .. t)
  elseif mensaje ~= "" then
    screen.text(mensaje)
  end

  -- medidor de entrada con la marca del umbral
  local escala = function(v) return util.clamp(math.sqrt(v), 0, 1) * 128 end
  screen.level(2)
  screen.rect(0, 52, 128, 3)
  screen.fill()
  screen.level(sonando and 15 or 8)
  screen.rect(0, 52, escala(a), 3)
  screen.fill()
  screen.level(15)
  screen.rect(escala(umbral), 50, 1, 7)
  screen.fill()

  -- abajo: modo y volumen
  screen.level(4)
  screen.move(0, 63)
  screen.text(MODOS[params:get("coincidencia")])
  screen.move(128, 63)
  screen.text_right("vol " .. math.floor(params:get("volumen") * 100))
  if mensaje ~= "" and ultimo_sonido then
    screen.move(64, 63)
    screen.text_center(mensaje)
  end

  screen.update()
end

function cleanup()
  for _, p in ipairs(polls) do p:stop() end
  if pantalla then pantalla:stop() end
  midi_soltar()
  callar_todo()
end
