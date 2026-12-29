// Engine_FxBox
// motor de FXBOX para norns
//
// entrada estéreo + granulador de cinta
//   -> drive -> modulación -> delay -> reverb -> EQ -> salida
//
// la cinta se carga entera en la RAM (canal 1 del archivo),
// así que puede durar mucho más que el buffer de softcut.

Engine_FxBox : CroneEngine {
	var <synth, <buf, <posBus, saltos = 0;

	*new { arg context, doneCallback;
		^super.new(context, doneCallback);
	}

	alloc {
		var s = context.server;

		// buffer vacío hasta que se cargue una cinta
		buf = Buffer.alloc(s, s.sampleRate, 1);
		posBus = Bus.control(s, 1);

		SynthDef(\fxbox, {
			arg inL, inR, out, buf, posBus,
			inLevel = 1, outLevel = 1,
			// granulador
			gLevel = 0, gDensity = 12, gSize = 0.2, gPitch = 0, gPitchRand = 0,
			gPos = 0, gPosTrig = 0, gSpeed = 1, gJitter = 0.05, gSpread = 0.5,
			gReverse = 0, gRandom = 1,
			// drive
			drvOn = 0, drvAmt = 0.3, drvTone = 6000, drvType = 0, drvMix = 1,
			// modulación
			modOn = 0, modType = 0, modRate = 0.5, modDepth = 0.5, modFb = 0.3, modMix = 0.5,
			// delay
			dlyOn = 0, dlyTime = 0.375, dlyFb = 0.4, dlyTone = 4000, dlyMix = 0.3, dlyPing = 0,
			// reverb
			revOn = 0, revSize = 0.7, revDamp = 0.4, revMix = 0.3,
			// ecualizador
			eqOn = 0, eqLow = 0, eqMidFreq = 1000, eqMid = 0, eqHigh = 0;

			var input, src, frames, ptr, trig, dur, rate, pos, pan, grains;
			var fbIn, x, wet, lfo, modDel, chorus, flange, trem, flangeOut;
			var dlyIn, dl, dlyOut, rev;

			fbIn = LocalIn.ar(4);

			// ---- entrada
			input = [In.ar(inL), In.ar(inR)] * inLevel.lag(0.05);

			// ---- granulador de cinta
			frames = BufFrames.kr(buf).max(1);
			// cabezal: avanza por la cinta a la velocidad dada (0 = congelado);
			// salta a gPos cada vez que cambia gPosTrig (un contador de saltos)
			ptr = Phasor.ar(Changed.kr(gPosTrig), gSpeed.lag(0.1) * BufRateScale.kr(buf), 0, frames, gPos * frames);
			Out.kr(posBus, A2K.kr(ptr) / frames);

			trig = Select.ar(gRandom, [Impulse.ar(gDensity), Dust.ar(gDensity)]);
			dur = gSize.lag(0.05);
			rate = (gPitch + (TRand.ar(-1, 1, trig) * gPitchRand)).midiratio
				* BufRateScale.kr(buf)
				* ((TRand.ar(0, 1, trig) < gReverse) * -2 + 1);
			pos = ((ptr / frames) + (TRand.ar(-1, 1, trig) * gJitter / BufDur.kr(buf).max(0.01))).wrap(0, 1);
			pan = TRand.ar(-1, 1, trig) * gSpread;
			grains = GrainBuf.ar(2, trig, dur, buf, rate, pos, 4, pan, -1, 256);
			// compensación aproximada del volumen según cuántos granos se superponen
			grains = grains * (gDensity * dur).max(1).sqrt.reciprocal;

			src = input + (grains * gLevel.lag(0.05));

			// ---- drive
			x = src * (1 + (drvAmt.lag(0.05) * 30));
			wet = Select.ar(drvType, [x.tanh, x.clip2(1), x.fold2(1), x.softclip]);
			wet = LPF.ar(wet, drvTone.lag(0.05)) * (1 + (drvAmt.lag(0.05) * 3)).reciprocal * 0.9;
			x = src + ((wet - src) * (drvMix * drvOn).lag(0.05));

			// ---- modulación: chorus, flanger o trémolo
			lfo = SinOsc.kr(modRate, [0, pi / 2]);
			modDel = Select.kr(modType.min(1), [
				0.015 + (lfo * modDepth * 0.008),   // chorus
				0.003 + (lfo * modDepth * 0.0028)   // flanger
			]);
			chorus = DelayC.ar(x, 0.05, modDel);
			flange = DelayC.ar(x + (fbIn[0..1] * modFb.clip(0, 0.95)), 0.05, modDel);
			trem = x * (1 - (modDepth * (lfo + 1) * 0.5));
			flangeOut = Select.ar(modType.clip(0, 1) * (modType < 2), [DC.ar(0) ! 2, flange]);
			wet = Select.ar(modType, [chorus, flange, trem]);
			// el trémolo es todo efecto; chorus y flanger se mezclan
			x = x + ((wet - x) * (Select.kr(modType >= 2, [modMix, 1]) * modOn).lag(0.05));

			// ---- delay (con ping-pong opcional)
			dlyIn = x + (fbIn[2..3] * dlyFb.clip(0, 1.05));
			dl = DelayC.ar(dlyIn, 4, dlyTime.lag(0.3));
			dl = HPF.ar(LPF.ar(dl, dlyTone.lag(0.05)), 60);
			dlyOut = Select.ar(dlyPing, [dl, dl.reverse]).tanh;
			x = x + (dl * (dlyMix * dlyOn).lag(0.05));

			LocalOut.ar(flangeOut ++ dlyOut);

			// ---- reverb
			rev = FreeVerb2.ar(x[0], x[1], 1, revSize.lag(0.1), revDamp.lag(0.1));
			x = (x * (1 - (revMix * revOn).lag(0.05))) + (rev * (revMix * revOn).lag(0.05));

			// ---- ecualizador de tres bandas
			wet = BLowShelf.ar(x, 200, 1, eqLow.lag(0.05));
			wet = BPeakEQ.ar(wet, eqMidFreq.lag(0.05), 1, eqMid.lag(0.05));
			wet = BHiShelf.ar(wet, 4000, 1, eqHigh.lag(0.05));
			x = Select.ar(eqOn, [x, wet]);

			// ---- salida
			x = LeakDC.ar(x) * outLevel.lag(0.05);
			Out.ar(out, Limiter.ar(x, 0.98, 0.01));
		}).add;

		s.sync;

		synth = Synth.new(\fxbox, [
			\inL, context.in_b[0].index,
			\inR, context.in_b[1].index,
			\out, context.out_b.index,
			\buf, buf,
			\posBus, posBus.index
		], context.xg);

		// un comando por cada parámetro del synth
		[
			\inLevel, \outLevel,
			\gLevel, \gDensity, \gSize, \gPitch, \gPitchRand, \gSpeed, \gJitter,
			\gSpread, \gReverse, \gRandom,
			\drvOn, \drvAmt, \drvTone, \drvType, \drvMix,
			\modOn, \modType, \modRate, \modDepth, \modFb, \modMix,
			\dlyOn, \dlyTime, \dlyFb, \dlyTone, \dlyMix, \dlyPing,
			\revOn, \revSize, \revDamp, \revMix,
			\eqOn, \eqLow, \eqMidFreq, \eqMid, \eqHigh
		].do({ arg name;
			this.addCommand(name, "f", { arg msg; synth.set(name, msg[1]); });
		});

		// salta el cabezal de la cinta a una posición (0-1)
		this.addCommand(\seek, "f", { arg msg;
			saltos = saltos + 1;
			synth.set(\gPos, msg[1], \gPosTrig, saltos);
		});

		// carga una cinta: ruta, cuadros máximos (-1 = entera)
		this.addCommand(\load, "si", { arg msg;
			var path = msg[1].asString, maxFrames = msg[2].asInteger;
			if(maxFrames <= 0, { maxFrames = -1 });
			Buffer.readChannel(s, path, 0, maxFrames, [0], { arg b;
				var old = buf;
				buf = b;
				saltos = saltos + 1;
				synth.set(\buf, b, \gPos, 0, \gPosTrig, saltos);
				old.free;
				postln("FxBox: cinta cargada, " ++ b.duration.round(0.1) ++ " s");
			});
		});

		this.addPoll(\pos, { posBus.getSynchronous });
	}

	free {
		synth.free;
		buf.free;
		posBus.free;
	}
}
