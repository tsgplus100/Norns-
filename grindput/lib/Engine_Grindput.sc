// Engine_Grindput
// motor de análisis para GRINDPUT (grindput.lua).
// no suena: solo escucha las dos entradas del norns y mide,
// para cada una, el brillo (centroide espectral), cuánto ruido
// hay (planitud espectral) y la energía en graves, medios y agudos.
// el nivel y el tono los da el propio norns (amp_in y pitch_in).

Engine_Grindput : CroneEngine {
	var synths;
	var buses;

	*new { arg context, doneCallback;
		^super.new(context, doneCallback);
	}

	alloc {
		var nombres = [\brillo, \ruido, \graves, \medios, \agudos];
		var lados = [\l, \r];

		SynthDef(\grindput_analisis, {
			arg in = 0, b_brillo = 0, b_ruido = 0, b_graves = 0,
			b_medios = 0, b_agudos = 0;
			var sig = In.ar(in, 1);
			var chain = FFT(LocalBuf(1024), sig);
			// en silencio el centroide puede dar NaN: lo limpiamos
			var brillo = Sanitize.kr(SpecCentroid.kr(chain), 0);
			var ruido = Sanitize.kr(SpecFlatness.kr(chain), 0);
			var graves = Amplitude.kr(LPF.ar(LPF.ar(sig, 250), 250), 0.01, 0.12);
			var medios = Amplitude.kr(BPF.ar(sig, 1200, 1.2), 0.01, 0.12);
			var agudos = Amplitude.kr(HPF.ar(HPF.ar(sig, 4000), 4000), 0.01, 0.12);
			Out.kr(b_brillo, Lag.kr(brillo, 0.05));
			Out.kr(b_ruido, Lag.kr(ruido, 0.05));
			Out.kr(b_graves, graves);
			Out.kr(b_medios, medios);
			Out.kr(b_agudos, agudos);
		}).add;

		context.server.sync;

		// buses[lado][señal]
		buses = Array.fill(2, { Array.fill(nombres.size, { Bus.control(context.server, 1) }) });

		synths = Array.fill(2, { arg i;
			Synth.new(\grindput_analisis, [
				\in, context.in_b[i].index,
				\b_brillo, buses[i][0].index,
				\b_ruido, buses[i][1].index,
				\b_graves, buses[i][2].index,
				\b_medios, buses[i][3].index,
				\b_agudos, buses[i][4].index,
			], context.xg);
		});

		// polls: brillo_l, ruido_l, graves_l, ... brillo_r, ...
		lados.do({ arg lado, i;
			nombres.do({ arg nombre, k;
				var bus = buses[i][k];
				this.addPoll((nombre ++ "_" ++ lado).asSymbol, { bus.getSynchronous });
			});
		});
	}

	free {
		synths.do({ arg s; s.free });
		buses.do({ arg fila; fila.do({ arg b; b.free }) });
	}
}
