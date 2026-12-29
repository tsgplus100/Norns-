// Engine_FxBox 2.0
// motor de FXBOX para norns: granulador estéreo para drones
//
// la entrada estéreo se graba sin parar en una memoria de 30 s
// (un búfer por canal). los granos leen de esa memoria:
//
//   en vivo   los granos siguen a la entrada, un poco atrás
//   stretch   la memoria se congela y los granos recorren los
//             últimos N segundos (ventana) tantas veces más lento
//             como diga el estiramiento
//   congelar  el cabezal se detiene: un instante sostenido
//
// entrada seca + granos -> phaser -> delay -> reverb -> salida

Engine_FxBox : CroneEngine {
	classvar memoria = 30;
	var <synth, <bufL, <bufR, <posBus;

	*new { arg context, doneCallback;
		^super.new(context, doneCallback);
	}

	alloc {
		var s = context.server;

		bufL = Buffer.alloc(s, s.sampleRate * memoria, 1);
		bufR = Buffer.alloc(s, s.sampleRate * memoria, 1);
		posBus = Bus.control(s, 3);

		SynthDef(\fxbox2, {
			arg inL, inR, out, bufL, bufR, posBus,
			inLevel = 1, inMono = 0, dryLevel = 1, outLevel = 1,
			// granulador
			gLevel = 0.8, gDensity = 8, gSize = 0.6, gJitter = 0.3, gSpread = 0.5,
			gPitch = 0, gPitchRand = 0, gScale = 0, gReverse = 0,
			// stretch y congelar
			stretchOn = 0, stretch = 8, window = 6, freeze = 0,
			// phaser
			phOn = 0, phRate = 0.1, phDepth = 0.7, phFb = 0.5, phMix = 0.5,
			// delay
			dlyOn = 0, dlyTime = 0.6, dlyFb = 0.5, dlyTone = 3500, dlyMix = 0.3, dlyPing = 1,
			// reverb
			revOn = 1, revTime = 8, revDamp = 0.5, revMix = 0.35;

			var sr = SampleRate.ir, frames = BufFrames.kr(bufL);
			var l, r, rec, wp, win, scanRate, scan, offset, maxRate, base;
			var trig, dur, semis, rate, jit, pos, panL, panR, grains, norm;
			var fbIn, x, lfo, freq, ph, dlyIn, dl, dlyOut, revL, revR, rev;

			fbIn = LocalIn.ar(4);

			// ---- entrada estéreo (o mono: el canal izquierdo a los dos lados)
			l = In.ar(inL) * inLevel.lag(0.05);
			r = Select.ar(inMono, [In.ar(inR), In.ar(inL)]) * inLevel.lag(0.05);

			// ---- memoria: graba siempre, salvo en stretch o congelada.
			// sin grabar, cada cuadro se reescribe consigo mismo.
			rec = (1 - stretchOn) * (1 - freeze);
			wp = Phasor.ar(0, rec, 0, frames);
			BufWr.ar(Select.ar(rec, [BufRd.ar(1, bufL, wp, 1, 1), l]), bufL, wp);
			BufWr.ar(Select.ar(rec, [BufRd.ar(1, bufR, wp, 1, 1), r]), bufR, wp);

			// ---- de dónde leen los granos
			dur = gSize.lag(0.1);
			maxRate = (gPitch.abs + gPitchRand).midiratio;
			// en vivo: atrás del cabezal de grabación lo justo para no pisarlo
			offset = ((dur * maxRate) + gJitter + 0.02) * sr;
			// stretch: recorre la ventana a 1/estiramiento de velocidad,
			// empezando cerca de lo último que entró
			win = (window.clip(0.5, memoria - 2) * sr);
			scanRate = stretch.max(1).reciprocal * (1 - freeze);
			scan = Phasor.ar(stretchOn, scanRate, 0, win, win - offset.min(win * 0.5));
			base = Select.ar(stretchOn, [wp - offset, wp - win + scan]);

			// ---- granos
			trig = Dust.ar(gDensity.lag(0.1));
			semis = Select.ar(gScale, [
				TRand.ar(-1, 1, trig) * gPitchRand,
				// octavas: la variación es la probabilidad de saltar
				TIRand.ar(-1, 1, trig) * 12 * (TRand.ar(0, 24, trig) < gPitchRand),
				// quintas y octavas
				Select.ar(TIRand.ar(0, 4, trig), [DC.ar(-12), DC.ar(-5), DC.ar(7), DC.ar(12), DC.ar(19)])
					* (TRand.ar(0, 24, trig) < gPitchRand)
			]);
			rate = (gPitch + semis).midiratio * ((TRand.ar(0, 1, trig) < gReverse) * -2 + 1);
			jit = TRand.ar(0, 1, trig) * gJitter * sr;
			pos = ((base - jit) / frames).wrap(0, 1);
			// apertura 0: cada canal en su lado; 1: cada grano en cualquier lugar
			panL = (TRand.ar(-1, 1, trig) * gSpread) - (1 - gSpread);
			panR = (TRand.ar(-1, 1, trig) * gSpread) + (1 - gSpread);
			grains = GrainBuf.ar(2, trig, dur, bufL, rate, pos, 4, panL, -1, 128)
				+ GrainBuf.ar(2, trig, dur, bufR, rate, pos, 4, panR, -1, 128);
			norm = (gDensity * dur).max(1).sqrt.reciprocal;
			grains = grains * norm * gLevel.lag(0.05);

			Out.kr(posBus, [A2K.kr(wp) / frames, A2K.kr(base / frames).wrap(0, 1), win / frames]);

			x = ([l, r] * dryLevel.lag(0.05)) + grains;

			// ---- phaser estéreo: seis pasa-todo barridos por un LFO,
			// con los dos lados desfasados un cuarto de ciclo
			lfo = SinOsc.kr(phRate.lag(0.1), [0, pi / 2]) * 0.5 + 0.5;
			freq = 120 * (2 ** (lfo * phDepth.lag(0.1) * 5.5));
			ph = x + (fbIn[0..1] * phFb.clip(0, 0.9));
			6.do { ph = BAllPass.ar(ph, freq, 0.8) };
			x = x + ((ph - x) * (phMix * phOn).lag(0.05) * 0.5);

			// ---- delay estéreo (ping-pong opcional)
			dlyIn = x + (fbIn[2..3] * dlyFb.clip(0, 1.0));
			dl = DelayC.ar(dlyIn, 4, dlyTime.lag(0.5));
			dl = HPF.ar(LPF.ar(dl, dlyTone.lag(0.05)), 50);
			dlyOut = Select.ar(dlyPing, [dl, dl.reverse]).tanh;
			x = x + (dl * (dlyMix * dlyOn).lag(0.05));

			LocalOut.ar(ph ++ dlyOut);

			// ---- reverb larga: una GVerb por canal, cruzadas
			revL = GVerb.ar(x[0], 60, revTime.lag(0.5), revDamp, 0.5, 15, 0, 0.4, 1, 100);
			revR = GVerb.ar(x[1], 60, revTime.lag(0.5), revDamp, 0.5, 15, 0, 0.4, 1, 100);
			rev = ((revL * [1, 0.35]) + (revR * [0.35, 1])) * 0.25;
			x = (x * (1 - ((revMix * revOn).lag(0.05) * 0.5))) + (rev * (revMix * revOn).lag(0.05));

			x = LeakDC.ar(x) * outLevel.lag(0.05);
			Out.ar(out, Limiter.ar(x, 0.95, 0.01));
		}).add;

		s.sync;

		synth = Synth.new(\fxbox2, [
			\inL, context.in_b[0].index,
			\inR, context.in_b[1].index,
			\out, context.out_b.index,
			\bufL, bufL, \bufR, bufR,
			\posBus, posBus.index
		], context.xg);

		[
			\inLevel, \inMono, \dryLevel, \outLevel,
			\gLevel, \gDensity, \gSize, \gJitter, \gSpread,
			\gPitch, \gPitchRand, \gScale, \gReverse,
			\stretchOn, \stretch, \window, \freeze,
			\phOn, \phRate, \phDepth, \phFb, \phMix,
			\dlyOn, \dlyTime, \dlyFb, \dlyTone, \dlyMix, \dlyPing,
			\revOn, \revTime, \revDamp, \revMix
		].do({ arg name;
			this.addCommand(name, "f", { arg msg; synth.set(name, msg[1]); });
		});

		// borra la memoria
		this.addCommand(\clear, "", { bufL.zero; bufR.zero; });

		// cabezal de grabación, cabezal de los granos y ancho de la ventana (0-1)
		this.addPoll(\rec_pos, { posBus.getnSynchronous(3)[0] });
		this.addPoll(\grain_pos, { posBus.getnSynchronous(3)[1] });
		this.addPoll(\window_size, { posBus.getnSynchronous(3)[2] });
	}

	free {
		synth.free;
		bufL.free;
		bufR.free;
		posBus.free;
	}
}
