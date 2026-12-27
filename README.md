# DYMANIC CHAIN — Sidechain Dynamic EQ (VST3, Windows x64)

## Árbol

```
DYMANIC_CHAIN/
├── CMakeLists.txt
├── README.md
├── .gitignore
├── .github/workflows/build.yml
├── Source/
│   ├── PluginProcessor.h / .cpp
│   ├── PluginEditor.h / .cpp
│   ├── DSP/  EnvelopeFollower.h · DynamicEQBand.h · SpectrumAnalyzer.h
│   └── UI/   LookAndFeel.h/.cpp · SpectrumComponent.h/.cpp
└── Tests/Tests.cpp
```

## Decisiones de DSP

- **Filtros.** SVF TPT en doble precisión. La banda es un shelf agudo (+G) en el borde
  inferior seguido de otro (-G) en el superior: G entre bordes, 0 dB fuera, fase mínima.
  Con 0 dB de ganancia es transparente. En los bordes la ganancia es aproximadamente G/2,
  y en bandas muy estrechas con pendiente suave no se llega al valor completo de G.
- **Modulación rápida.** La ganancia se recalcula en cada muestra; las frecuencias se
  suavizan y se actualizan cada 16 muestras. Pendiente, forma y ST/MID/SIDE cambian con
  un crossfade de 20 ms entre dos cadenas.
- **Regla EXT.** La llave sale solo del bus Sidechain. Si no supera -80 dBFS durante
  50 ms, la reducción objetivo es 0 dB (también en EXPAND) y se libera con RELEASE.
- **PDC.** Latencia = lookahead + oversampling, informada con `setLatencySamples()` desde
  el hilo de mensajes. Dry, bypass y delta usan el mismo retardo. LOOKAHEAD y
  OVERSAMPLING no son automatizables, porque cambiar la latencia en reproducción corta audio.
- **Hilo de audio.** Sin asignaciones ni locks en el código propio; la interfaz lee
  atómicos y FIFOs `AbstractFifo`.
- **Buses.** `Main` (estéreo) y `Sidechain` (estéreo, también admite mono o desactivado).

## Semántica de los controles

| Control | Comportamiento |
|---|---|
| COMPRESS | Actúa cuando la llave **supera** THRESHOLD |
| EXPAND | Actúa cuando la llave está **por debajo** de THRESHOLD (con señal externa presente) |
| RANGE | Máximo de ganancia. Negativo corta, positivo realza. En 0 dB no hay efecto |
| RATIO | 1:1 a ∞:1 |
| ST / MID / SIDE | Qué componente se procesa. OUTPUT se aplica a ese componente |
| FREE | El detector usa sus propios bordes (tiradores rosas en la parte baja del visor) |
| AUDITION | Off → Key (llave filtrada) → Band → Delta (lo que cambia la EQ) |
| BELL (Expert) | Solo en FULL / CUSTOM: campana con Q para resonancias. PENDIENTE solo afecta al detector |

En el visor: arrastra los bordes o el interior de la banda; la rueda cambia el ancho.
Doble clic en un control lo devuelve a su valor inicial.

## Subir a GitHub y compilar

1. En GitHub: **New repository** (vacío).
2. Descomprime el ZIP. La forma más segura de subirlo es GitHub Desktop
   (*Add local repository* → *Publish*). Si usas **Add file → Upload files** en la web,
   comprueba que se haya subido `.github/workflows/build.yml`; las carpetas que empiezan
   por punto a veces se quedan fuera. Si falta: **Add file → Create new file**, escribe esa
   ruta como nombre y pega el contenido.
3. Abre la pestaña **Actions**. El workflow arranca solo al hacer push a `main`
   (o con **Run workflow**).
4. Cuando termine en verde, baja a **Artifacts** y descarga `DYMANIC_CHAIN-Windows-x64`.
5. Copia la carpeta `DYMANIC_CHAIN.vst3` completa en `C:\Program Files\Common Files\VST3\`.
6. En FL Studio: **Options → Manage plugins → Find installed plugins**.

Si el build falla, copia el primer bloque en rojo del log y pégalo en el chat.

## Checklist en FL Studio

Ejemplo: el kick (insert 1) controla al bajo (insert 2).

1. Carga DYMANIC CHAIN en un slot del insert del bajo.
2. Selecciona el insert del kick, clic derecho en la flecha de envío del insert del bajo →
   **Sidechain to this track**. El kick sigue sonando en el Master.
3. Abre los ajustes del wrapper (icono de engranaje) → pestaña **Processing** →
   **Connections**: pulsa **Auto map inputs**, o asigna a mano la entrada Sidechain al kick.
4. En el plugin: **EXT**, LOW / SUB, RANGE -12 dB, baja THRESHOLD hasta ver reducción.

Comprobaciones:

- [ ] La curva rosa (SC) se mueve con el kick y el medidor de GR responde.
- [ ] Silencia el kick: el GR vuelve a 0 y aparece **No SC Signal**.
- [ ] Con el kick silenciado y el bajo fuerte, no hay ninguna reducción.
- [ ] AUDITION → Key: se oye solo el kick filtrado.
- [ ] Sube LOOKAHEAD a 10 ms con la reproducción parada: el bajo sigue a tiempo.
- [ ] Guarda, cierra y reabre el proyecto: se conservan los ajustes y el ruteo.
- [ ] Repite con **Sidechain to this track only**. Esa opción quita los demás envíos del
      kick (incluido el Master), así que dejará de oírse directamente.

## Licencia de JUCE

JUCE se ofrece bajo AGPLv3 o licencia comercial. Para vender el plugin sin publicar tu
código, revisa los términos en https://juce.com.
