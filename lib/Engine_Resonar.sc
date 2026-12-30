// Engine_Resonar
// motor de RESONAR para norns
//
// la entrada estéreo se parte en dos bandas:
//
//   graves y medios  -> seis resonadores afinados solos: un detector
//                       escucha esta banda, cambia de nota solo cuando
//                       está seguro y se desliza lento hacia ella
//   agudos           -> difuminado espectral: los transientes
//                       (pájaros, grillos) se derriten en una nube
//
// las dos bandas -> reverb larga -> salida

Engine_Resonar : CroneEngine {
	var <synth, <notaBus;

	*new { arg context, doneCallback;
		^super.new(context, doneCallback);
	}

	alloc {
		var s = context.server;
		notaBus = Bus.control(s, 3);

		SynthDef(\resonar, {
			arg inL, inR, out, notaBus,
			inLevel = 1, inMono = 0, outLevel = 1,
			xover = 1500, lowLevel = 1, highLevel = 1,
			// detección de la nota
			umbral = 0.01, claridad = 0.85, estab = 1.5, glide = 4, quant = 1, fijar = 0,
			registro = 0, afinacion = 0,
			// resonadores
			resOn = 1, resType = 0, resDecay = 6, resMix = 0.7, resBright = 5000, resGain = 1,
			// difuminado
			blurOn = 1, blurAmt = 0.5, blurMix = 0.7, blurFreeze = 0,
			// reverb
			revOn = 1, revTime = 10, revDamp = 0.5, revMix = 0.35;

			var semis = NamedControl.kr(\semis, [0, 7, 12, 0, 0, 0]);
			var amps = NamedControl.kr(\amps, [1, 0.8, 0.7, 0, 0, 0], 2);
			var l, r, xf, low, high, mono, pitch, amp, conf, midi, cand, held, since, target, primera, nota;
			var dec, freqs, res, x, chain, blur, rev, revL, revR;

			// ---- entrada
			l = In.ar(inL) * inLevel.lag(0.05);
			r = Select.ar(inMono, [In.ar(inR), In.ar(inL)]) * inLevel.lag(0.05);

			// ---- cruce Linkwitz-Riley de 4.º orden
			xf = xover.lag(0.3);
			low = LPF.ar(LPF.ar([l, r], xf), xf);
			high = HPF.ar(HPF.ar([l, r], xf), xf);

			// ---- detección de la nota sobre graves y medios
			mono = low.sum * 0.5;
			pitch = Pitch.kr(mono, 220, 50, 1500, 100, 16, 7, 0.002, 0.5, 1, 1);
			amp = Amplitude.kr(mono, 0.05, 0.5);
			conf = (pitch[1] > claridad) * (amp > umbral);
			midi = pitch[0].cpsmidi;
			cand = Select.kr(quant, [midi, midi.round(1)]);
			// sigue al detector solo cuando está seguro
			held = Gate.kr(cand, conf);
			// y la nota cambia solo si se mantiene estable un tiempo
			since = Sweep.kr(Changed.kr(held, 0.4), 1);
			target = Gate.kr(held, (since > estab) * (1 - fijar));
			// hasta la primera nota segura queda en la 3; esa primera nota
			// llega de golpe y desde ahí se desliza
			primera = DelayN.kr(SetResetFF.kr(target > 0), 0.5, 0.5);
			target = Select.kr(target > 0, [57, target]);
			nota = Lag2.kr(target, glide * primera) + (registro * 12) + afinacion;
			Out.kr(notaBus, [nota, conf, amp]);

			// ---- seis resonadores por canal, normalizados para que una
			// senoidal en su frecuencia salga con el mismo nivel
			dec = resDecay.lag(0.5);
			freqs = (nota + semis.lag(0.3)).midicps.clip(30, 6000);
			res = [0, 1].collect({ arg c;
				freqs.collect({ arg f, i;
					var ringz = Ringz.ar(low[c], f, dec) / (3475 * dec);
					var comb = CombC.ar(low[c], 1 / 30, f.reciprocal, dec) / (0.145 * dec * f);
					Select.ar(resType, [ringz, comb]) * amps[i]
				}).sum
			});
			res = LPF.ar(res * resGain * 4, resBright.lag(0.1)).tanh;
			low = low + ((res - low) * (resMix * resOn).lag(0.1));

			// ---- difuminado espectral de los agudos: se borronean las
			// frecuencias, se dispersan las fases y una red de pasa-todo
			// alarga el resultado en el tiempo
			blur = [0, 1].collect({ arg c;
				var b;
				chain = FFT(LocalBuf(2048), high[c]);
				chain = PV_MagFreeze(chain, blurFreeze);
				chain = PV_MagSmear(chain, (blurAmt.lag(0.2) * 24).round(1));
				chain = PV_Diffuser(chain, Dust.kr(1 + (blurAmt * 12)));
				b = IFFT(chain);
				[0.031, 0.047, 0.061, 0.083, 0.107].do({ arg d, i;
					b = AllpassN.ar(b, 0.2, d * (1 + (c * 0.13)), 0.1 + (blurAmt.lag(0.2) * 5));
				});
				b
			});
			high = high + ((blur * 0.7 - high) * (blurMix * blurOn).lag(0.1));

			x = (low * lowLevel.lag(0.05)) + (high * highLevel.lag(0.05));

			// ---- reverb larga: una GVerb por canal, cruzadas
			revL = GVerb.ar(x[0], 60, revTime.lag(0.5), revDamp, 0.5, 15, 0, 0.4, 1, 100);
			revR = GVerb.ar(x[1], 60, revTime.lag(0.5), revDamp, 0.5, 15, 0, 0.4, 1, 100);
			rev = ((revL * [1, 0.35]) + (revR * [0.35, 1])) * 0.25;
			x = (x * (1 - ((revMix * revOn).lag(0.05) * 0.5))) + (rev * (revMix * revOn).lag(0.05));

			x = LeakDC.ar(x) * outLevel.lag(0.05);
			Out.ar(out, Limiter.ar(x, 0.95, 0.01));
		}).add;

		s.sync;

		synth = Synth.new(\resonar, [
			\inL, context.in_b[0].index,
			\inR, context.in_b[1].index,
			\out, context.out_b.index,
			\notaBus, notaBus.index
		], context.xg);

		[
			\inLevel, \inMono, \outLevel, \xover, \lowLevel, \highLevel,
			\umbral, \claridad, \estab, \glide, \quant, \fijar, \registro, \afinacion,
			\resOn, \resType, \resDecay, \resMix, \resBright, \resGain,
			\blurOn, \blurAmt, \blurMix, \blurFreeze,
			\revOn, \revTime, \revDamp, \revMix
		].do({ arg name;
			this.addCommand(name, "f", { arg msg; synth.set(name, msg[1]); });
		});

		// las seis voces: semitonos sobre la nota y ganancia de cada una
		this.addCommand(\voces, "ffffffffffff", { arg msg;
			synth.set(\semis, msg[1..6], \amps, msg[7..12]);
		});

		// nota que suena (midi), si el detector está seguro (0/1) y nivel
		this.addPoll(\nota, { notaBus.getnSynchronous(3)[0] });
		this.addPoll(\seguro, { notaBus.getnSynchronous(3)[1] });
		this.addPoll(\nivel_graves, { notaBus.getnSynchronous(3)[2] });
	}

	free {
		synth.free;
		notaBus.free;
	}
}
