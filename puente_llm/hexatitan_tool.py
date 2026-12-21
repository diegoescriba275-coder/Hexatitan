#!/usr/bin/env python3
"""Puente HexaTitan <-> LLM: cerebro fisico como herramientas.

Idea y autoria: Didac (2026-12-21). Implementacion: Muse.
Motor HexaTitan 0.12 real via ctypes (libhexatitan.so, fluido_*),
planificador MPPI / hibrido A*+MPC del experimento del agente que
imagina. Instancia persistente con lock: segura entre hilos (las
llamadas se serializan; el motor C no es reentrante por instancia).

Dominio [-1,1]x[-1,1], flujo de entrada u=1 en x=-1, 2D.
Toda respuesta es un dict JSON con numeros medidos, ms empleados y
aviso de incertidumbre: el error de campo frente al solver medido en
el experimento del agente (RMSE vectorial segun n de obstaculos).
"""
import copy, ctypes, heapq, json, math, os, struct, threading, time
import numpy as np

BASE = os.path.dirname(os.path.abspath(__file__))
HX = os.path.abspath(os.path.join(BASE, '..', '..', '..'))
LIB_PATH = os.path.join(HX, 'libhexatitan.so')
PESOS = os.path.join(HX, 'weights', 'hexa_weights_7d.bin')
PESOS3D = os.path.join(HX, 'hexatitan3d', 'red3d_f2_s0.bin')

# Limites validados (fuera de esto se rechaza, no se inventa)
MAX_OBS = 8
RE_MIN, RE_MAX = 20.0, 400.0
RE_VALIDADO = (50.0, 300.0)      # zona del experimento del agente
MAX_PUNTOS = 4096
MAX_EMISORES = 16
SEG_MAX = 30.0
VEL_MAX_OBS = 1.0
MAX_VARIANTES = 8          # + base: cada variante con humo cuesta ~1 s
MAX_EVALUACIONES_OPT = 25  # presupuesto de busqueda en optimizar
MAX_SONDAS_ZONA = 17       # rejilla de sondas de zona_segura (n x n)
ERROR_CAMPO = {0: 0.099, 1: 0.099, 2: 0.255, 3: 0.362}  # RMSE medido

# --- Prototipo 3D fase 2 (hexatitan3d/RESULTADOS3D.md) ---
# Dominio [-1,1]^3, suelo y=-1, entrada uniforme u=1, Re nominal
# 30-300, red 20->64->64 rango 16, 8 expertos Top-1. Inferencia en
# numpy desde el .bin HX3D (sin torch): paridad con torch 7,4e-07,
# ~3,7 us/punto en lote frente a 0,84 us/punto del C AVX2 medido.
MAX_OBS3D = 4            # multi medido con 2; mas = sin medir
RE3D_MIN, RE3D_MAX = 30.0, 300.0
ERROR3D = {'general': 0.062, 'capsula': 0.051,
           'caja_pitch_roll': 0.083, 'multi': 0.158,
           'galileo': 0.182}  # RMSE u ciego/eval; galileo: media
# 6 escenas moviles contra solver (bench/validar_galileo3d.py)
TAU_MEZCLA3D = 0.25      # mezcla multi calibrada en fase 2

# Dinamica del agente (misma que experimento.py)
DT, VMAX, DRAG, R_AG, MAXP = 0.05, 0.9, 0.6, 0.03, 300
DIRS = np.array([[math.cos(a), math.sin(a)]
                 for a in np.linspace(0, 2 * math.pi, 16, endpoint=False)])


class _ObsEx(ctypes.Structure):
    _fields_ = [('cx', ctypes.c_float), ('cy', ctypes.c_float),
                ('ax', ctypes.c_float), ('ay', ctypes.c_float),
                ('angulo', ctypes.c_float), ('vx', ctypes.c_float),
                ('vy', ctypes.c_float), ('tipo', ctypes.c_int)]


def _num(v, nombre):
    if isinstance(v, bool) or not isinstance(v, (int, float)) \
            or not math.isfinite(v):
        raise ValueError(f'{nombre} debe ser un numero finito, no {v!r}')
    return float(v)


def _punto(p, nombre='punto'):
    if not isinstance(p, (list, tuple)) or len(p) != 2:
        raise ValueError(f'{nombre} debe ser [x, y], no {p!r}')
    x, y = _num(p[0], nombre + '.x'), _num(p[1], nombre + '.y')
    if abs(x) > 1.0 or abs(y) > 1.0:
        raise ValueError(f'{nombre} fuera del dominio [-1,1]x[-1,1]: {p!r}')
    return x, y


def sdf_obstaculos(puntos, obs, t=0.0):
    """SDF exacta (circulo / rectangulo girado), obs con velocidad
    extrapolada al instante t. puntos (...,2) -> (...)"""
    p = np.asarray(puntos, float)
    d = np.full(p.shape[:-1], 9.0)
    for o in obs:
        cx, cy = o['cx'] + o['vx'] * t, o['cy'] + o['vy'] * t
        if o['tipo'] == 'circulo':
            di = np.hypot(p[..., 0] - cx, p[..., 1] - cy) - o['ax']
        else:
            dx, dy = p[..., 0] - cx, p[..., 1] - cy
            c, s = math.cos(o['angulo']), math.sin(o['angulo'])
            lx, ly = c * dx + s * dy, -s * dx + c * dy
            qx, qy = np.abs(lx) - o['ax'], np.abs(ly) - o['ay']
            di = (np.hypot(np.maximum(qx, 0), np.maximum(qy, 0))
                  + np.minimum(np.maximum(qx, qy), 0))
        d = np.minimum(d, di)
    return d


def _punto3(p, nombre='punto'):
    if not isinstance(p, (list, tuple)) or len(p) != 3:
        raise ValueError(f'{nombre} debe ser [x, y, z], no {p!r}')
    x, y, z = (_num(p[0], nombre + '.x'), _num(p[1], nombre + '.y'),
               _num(p[2], nombre + '.z'))
    if abs(x) > 1.0 or abs(y) > 1.0 or abs(z) > 1.0:
        raise ValueError(f'{nombre} fuera del dominio [-1,1]^3: {p!r}')
    return x, y, z


def _rot3(yaw, pitch, roll):
    """R = Ry(yaw) Rz(pitch) Rx(roll), como modelo3d.py."""
    cy, sy = math.cos(yaw), math.sin(yaw)
    cp, sp = math.cos(pitch), math.sin(pitch)
    cr, sr = math.cos(roll), math.sin(roll)
    return np.array([[cy * cp, -cy * sp * cr + sy * sr,
                      cy * sp * sr + sy * cr],
                     [sp, cp * cr, -cp * sr],
                     [-sy * cp, sy * sp * cr + cy * sr,
                      -sy * sp * sr + cy * cr]])


def _sdf_normal3(puntos, o):
    """SDF exacta y normal de un obstaculo 3D. puntos (N,3).
    Replica entradas_torch de modelo3d.py (esfera/caja/capsula)."""
    p = np.asarray(puntos, float)
    d = p - np.array([o['cx'], o['cy'], o['cz']])
    ax, ay, az = o['ax'], o['ay'], o['az']
    if o['tipo'] == 'esfera':
        dist = np.linalg.norm(d, axis=1)
        sdf = dist - ax
        n = d / np.maximum(dist, 1e-12)[:, None]
        return sdf, n, d
    R = _rot3(o['yaw'], o['pitch'], o['roll'])
    loc = d @ R          # local = R^T d, por filas
    lx, ly, lz = loc[:, 0], loc[:, 1], loc[:, 2]
    if o['tipo'] == 'capsula':
        h = max(ay - ax, 0.0)
        gy = ly - np.clip(ly, -h, h)
        nk = np.sqrt(lx ** 2 + gy ** 2 + lz ** 2 + 1e-12)
        sdf = nk - ax
        g = np.stack([np.where(nk < 1e-9, 1.0, lx / nk), gy / nk,
                      lz / nk], 1)
    else:  # caja
        q = np.abs(loc) - np.array([ax, ay, az])
        fuera = np.maximum(q, 0.0)
        sdf = np.linalg.norm(fuera, axis=1) + np.minimum(
            q.max(axis=1), 0.0)
        g = fuera * np.sign(loc)
        dentro = sdf <= 0
        eje = np.argmax(q, axis=1)
        for k in range(3):
            m = dentro & (eje == k)
            g[m] = 0.0
            g[m, k] = np.sign(loc[m, k])
    ng = np.linalg.norm(g, axis=1, keepdims=True)
    g = g / np.maximum(ng, 1e-12)
    return sdf, g @ R.T, loc


def sdf_obstaculos3d(puntos, obs, t=0.0):
    """SDF exacta 3D (minimo entre obstaculos), centros
    extrapolados c+V*t si el obstaculo se mueve. (N,3)->(N,)"""
    p = np.atleast_2d(np.asarray(puntos, float))
    if not obs:
        return np.full(len(p), 9.0)
    return np.minimum.reduce(
        [_sdf_normal3(p, _obs_en_t(o, t))[0] for o in obs])


def _obs_en_t(o, t):
    if not t or not (o.get('vx') or o.get('vy') or o.get('vz')):
        return o
    q = dict(o)
    q['cx'] = o['cx'] + o['vx'] * t
    q['cy'] = o['cy'] + o['vy'] * t
    q['cz'] = o['cz'] + o['vz'] * t
    return q


def _galileo3(o):
    """Marco canonico Galileo 3D (como src/volumen.c): ex = flujo
    relativo (1-vx,-vy,-vz) normalizado, ey = vertical
    proyectada (sin ambiguedad de roll; referencia +z si el
    flujo relativo es casi vertical), ez = ex x ey. Devuelve
    Q (columnas ex,ey,ez), esc=|flujo relativo| y la orientacion
    canonica (yaw,pitch,roll) de Q^T R."""
    vel = np.array([o.get('vx', 0.0), o.get('vy', 0.0),
                    o.get('vz', 0.0)])
    ur = np.array([1.0, 0.0, 0.0]) - vel
    esc = float(np.linalg.norm(ur))
    ex = ur / esc if esc > 1e-6 else np.array([1.0, 0.0, 0.0])
    up = np.array([0.0, 1.0, 0.0])
    if abs(ex[1]) > 0.95:
        up = np.array([0.0, 0.0, 1.0])
    ey = up - (up @ ex) * ex
    ey = ey / np.linalg.norm(ey)
    ez = np.cross(ex, ey)
    Q = np.stack([ex, ey, ez], axis=1)
    if o['tipo'] == 'esfera':
        ang = (0.0, 0.0, 0.0)
    else:
        Rc = Q.T @ _rot3(o['yaw'], o['pitch'], o['roll'])
        pitch = math.asin(max(-1.0, min(1.0, Rc[1, 0])))
        if abs(math.cos(pitch)) > 1e-4:
            ang = (math.atan2(-Rc[2, 0], Rc[0, 0]), pitch,
                   math.atan2(-Rc[1, 2], Rc[1, 1]))
        else:
            ang = (0.0, pitch, 0.0)
    return Q, esc, ang, vel


def _cargar_red3d(ruta):
    """Pesos HX3D v1 a numpy float32 (layout de modelo3d.py)."""
    with open(ruta, 'rb') as f:
        data = f.read()
    magic, ver, IN, H, E, rank, OUT = struct.unpack_from('<7I', data, 0)
    if magic != 0x44335848 or (IN, H, E, rank, OUT) != (20, 64, 8, 16, 4):
        raise RuntimeError(f'pesos 3D incompatibles: {ruta}')
    fl = np.frombuffer(data, dtype='<f4', offset=28)
    pos = [0]

    def take(*shape):
        n = int(np.prod(shape))
        a = fl[pos[0]:pos[0] + n].reshape(shape).copy()
        pos[0] += n
        return a

    red = {'gate_w': take(IN, E), 'gate_b': take(E)}
    for nombre, forma in (('w1', (IN, H)), ('b1', (H,)),
                          ('a2', (H, rank)), ('b2m', (rank, H)),
                          ('b2', (H,)), ('w3', (H, OUT)), ('b3', (OUT,))):
        red[nombre] = [None] * E
    for e in range(E):
        for nombre, forma in (('w1', (IN, H)), ('b1', (H,)),
                              ('a2', (H, rank)), ('b2m', (rank, H)),
                              ('b2', (H,)), ('w3', (H, OUT)),
                              ('b3', (OUT,))):
            red[nombre][e] = take(*forma)
    if pos[0] != len(fl):
        raise RuntimeError('pesos 3D con tamano inesperado')
    return red


def _eco3d(red, inp):
    """Top-1 agrupando por experto: solo se calcula el elegido."""
    inp = np.asarray(inp, np.float32)
    idx = np.argmax(inp @ red['gate_w'] + red['gate_b'], axis=1)
    out = np.empty((len(inp), 4), np.float32)
    for e in range(8):
        m = idx == e
        if not m.any():
            continue
        h1 = np.tanh(inp[m] @ red['w1'][e] + red['b1'][e])
        h2 = np.tanh((h1 @ red['a2'][e]) @ red['b2m'][e] + red['b2'][e])
        out[m] = h2 @ red['w3'][e] + red['b3'][e]
    return out


class HexaTitanTool:
    """Herramientas fisicas para un LLM. Una instancia = una escena."""

    def __init__(self, rejilla=64, lib_path=LIB_PATH, pesos=PESOS):
        if rejilla not in (64, 128):
            raise ValueError('rejilla debe ser 64 o 128')
        if not os.path.exists(lib_path):
            raise RuntimeError(f'no existe la libreria {lib_path} '
                               '(compilar con make lib en hexatitan/)')
        if not os.path.exists(pesos):
            raise RuntimeError(f'no existen los pesos {pesos}')
        self._lock = threading.RLock()
        self.rejilla = rejilla
        lib = ctypes.CDLL(lib_path)
        lib.fluido_crear.restype = ctypes.c_void_p
        lib.fluido_crear.argtypes = [ctypes.c_char_p, ctypes.c_int]
        lib.fluido_destruir.argtypes = [ctypes.c_void_p]
        lib.fluido_obstaculos_ex.argtypes = [ctypes.c_void_p,
                                             ctypes.POINTER(_ObsEx),
                                             ctypes.c_int]
        lib.fluido_reynolds.argtypes = [ctypes.c_void_p, ctypes.c_float]
        lib.fluido_paso.argtypes = [ctypes.c_void_p, ctypes.c_float]
        lib.fluido_velocidad.argtypes = [ctypes.c_void_p, ctypes.c_float,
                                         ctypes.c_float,
                                         ctypes.POINTER(ctypes.c_float),
                                         ctypes.POINTER(ctypes.c_float)]
        lib.fluido_humo.restype = ctypes.c_float
        lib.fluido_humo.argtypes = [ctypes.c_void_p, ctypes.c_float,
                                    ctypes.c_float]
        lib.fluido_fijar_humo.argtypes = [ctypes.c_void_p, ctypes.c_float,
                                          ctypes.c_float, ctypes.c_float]
        lib.fluido_emitir_por_segundo.argtypes = [ctypes.c_void_p] + \
            [ctypes.c_float] * 5
        self._lib = lib
        self._f = lib.fluido_crear(pesos.encode(), rejilla)
        if not self._f:
            raise RuntimeError('fluido_crear fallo (pesos incompatibles?)')
        self._pesos = pesos
        self.obs = []
        self.re = 120.0
        self._escena_fijada = False
        self._t_escena = 0.0
        # Escena 3D (prototipo fase 2), pesos cargados al primer uso
        self.obs3d = []
        self.re3d = 120.0
        self._escena3d_fijada = False
        self._red3d = None

    def cerrar(self):
        with self._lock:
            if self._f:
                self._lib.fluido_destruir(self._f)
                self._f = None

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.cerrar()

    # ---------- utilidades internas (con lock ya tomado) ----------
    def _incertidumbre(self):
        n = len(self.obs)
        rmse = ERROR_CAMPO.get(n)
        if rmse is None:
            return {'error_campo_rmse': None,
                    'aviso': f'con {n} obstaculos el error de campo no '
                             'esta medido (medido hasta 3: RMSE 0,362); '
                             'tratar los numeros como orientativos'}
        return {'error_campo_rmse': rmse,
                'aviso': f'campo 2D aproximado: RMSE {rmse} frente al '
                         f'solver con {n} obstaculo(s), medido en el '
                         'experimento del agente que imagina'}

    def _respuesta(self, t0, **kw):
        r = {'dominio': '[-1,1]x[-1,1], flujo de entrada u=1 en x=-1, 2D',
             'ms': round((time.perf_counter() - t0) * 1e3, 3),
             'incertidumbre': self._incertidumbre()}
        r.update(kw)
        return r

    def _aplicar_escena(self, t=0.0):
        """Pasa obstaculos (extrapolados a t) y Re al motor y calcula
        la rejilla de velocidad: fluido_velocidad devuelve cero hasta
        llamar fluido_paso."""
        arr = (_ObsEx * max(len(self.obs), 1))()
        for i, o in enumerate(self.obs):
            arr[i] = _ObsEx(o['cx'] + o['vx'] * t, o['cy'] + o['vy'] * t,
                            o['ax'], o['ay'], o['angulo'], o['vx'], o['vy'],
                            0 if o['tipo'] == 'circulo' else 1)
        self._lib.fluido_obstaculos_ex(self._f, arr, len(self.obs))
        self._lib.fluido_reynolds(self._f, float(self.re))
        self._lib.fluido_paso(self._f, 1.0 / 60.0)

    def _viento(self, puntos):
        p = np.atleast_2d(np.asarray(puntos, float))
        out = np.empty((len(p), 2))
        vx, vy = ctypes.c_float(), ctypes.c_float()
        for i, (x, y) in enumerate(p):
            self._lib.fluido_velocidad(self._f, float(x), float(y),
                                       ctypes.byref(vx), ctypes.byref(vy))
            out[i] = vx.value, vy.value
        return out

    def _exigir_escena(self):
        if not self._escena_fijada:
            raise ValueError('primero hay que llamar fijar_escena')

    # ---------- herramientas ----------
    def fijar_escena(self, obstaculos, reynolds=120.0):
        """obstaculos: lista de dicts {tipo: circulo|rectangulo, cx, cy,
        radio | ax, ay, angulo, vx, vy}. reynolds en [20, 400]."""
        t0 = time.perf_counter()
        if not isinstance(obstaculos, list) or len(obstaculos) > MAX_OBS:
            raise ValueError(f'obstaculos debe ser una lista de hasta '
                             f'{MAX_OBS}')
        re = _num(reynolds, 'reynolds')
        if not (RE_MIN <= re <= RE_MAX):
            raise ValueError(f'Reynolds {re} fuera del rango aceptado '
                             f'[{RE_MIN:.0f}, {RE_MAX:.0f}]; la red no '
                             'esta validada fuera y no se extrapola')
        obs = []
        for i, o in enumerate(obstaculos):
            if not isinstance(o, dict):
                raise ValueError(f'obstaculo {i} debe ser un objeto')
            tipo = o.get('tipo')
            if tipo not in ('circulo', 'rectangulo'):
                raise ValueError(f'obstaculo {i}: tipo debe ser circulo '
                                 f'o rectangulo, no {tipo!r}')
            cx, cy = _punto([o.get('cx'), o.get('cy')], f'obstaculo {i}')
            vx = _num(o.get('vx', 0.0), 'vx')
            vy = _num(o.get('vy', 0.0), 'vy')
            if math.hypot(vx, vy) > VEL_MAX_OBS:
                raise ValueError(f'obstaculo {i}: velocidad mayor que '
                                 f'{VEL_MAX_OBS} (Galileo no validado)')
            if tipo == 'circulo':
                r = _num(o.get('radio'), 'radio')
                if not (0.02 <= r <= 0.6):
                    raise ValueError(f'obstaculo {i}: radio en [0,02, 0,6]')
                obs.append(dict(tipo=tipo, cx=cx, cy=cy, ax=r, ay=r,
                                angulo=0.0, vx=vx, vy=vy))
            else:
                ax = _num(o.get('ax'), 'ax')
                ay = _num(o.get('ay'), 'ay')
                ang = _num(o.get('angulo', 0.0), 'angulo')
                if not (0.02 <= ax <= 0.6 and 0.02 <= ay <= 0.6):
                    raise ValueError(f'obstaculo {i}: ax/ay en [0,02, 0,6]')
                obs.append(dict(tipo=tipo, cx=cx, cy=cy, ax=ax, ay=ay,
                                angulo=ang, vx=vx, vy=vy))
        with self._lock:
            self.obs, self.re = obs, re
            self._escena_fijada = True
            self._t_escena = 0.0
            self._aplicar_escena()
            avisos = []
            if not (RE_VALIDADO[0] <= re <= RE_VALIDADO[1]):
                avisos.append(f'Re={re:.0f} fuera de la zona medida en '
                              f'el experimento [{RE_VALIDADO[0]:.0f}, '
                              f'{RE_VALIDADO[1]:.0f}]: numeros menos fiables')
            if any(o['vx'] or o['vy'] for o in obs):
                avisos.append('obstaculos moviles: Galileo aproximado, '
                              'campo cuasi-estacionario')
            return self._respuesta(
                t0, ok=True, n_obstaculos=len(obs), reynolds=re,
                obstaculos=[{k: round(v, 4) if isinstance(v, float) else v
                             for k, v in o.items()} for o in obs],
                avisos=avisos)

    def consultar_campo(self, puntos):
        """Velocidad del viento en una lista de puntos [x,y] (lote)."""
        t0 = time.perf_counter()
        if not isinstance(puntos, list) or not (1 <= len(puntos)
                                                 <= MAX_PUNTOS):
            raise ValueError(f'puntos debe ser una lista de 1 a '
                             f'{MAX_PUNTOS} puntos [x, y]')
        pts = [_punto(p, f'punto {i}') for i, p in enumerate(puntos)]
        with self._lock:
            self._exigir_escena()
            v = self._viento(pts)
            d = sdf_obstaculos(np.array(pts), self.obs)
            return self._respuesta(t0, puntos=[
                {'x': x, 'y': y, 'vx': round(float(v[i, 0]), 4),
                 'vy': round(float(v[i, 1]), 4),
                 'rapidez': round(float(np.hypot(*v[i])), 4),
                 'sdf': round(float(d[i]), 4),
                 'dentro_de_obstaculo': bool(d[i] < 0)}
                for i, (x, y) in enumerate(pts)])

    def simular_humo(self, emisores, segundos=5.0, puntos_sonda=None,
                     zona=None):
        """Emite humo/gas y resume donde va: masa, centro, alcance y
        concentracion en puntos sonda. emisores: [{x,y,radio,tasa}]."""
        t0 = time.perf_counter()
        seg = _num(segundos, 'segundos')
        if not (0.1 <= seg <= SEG_MAX):
            raise ValueError(f'segundos en [0,1, {SEG_MAX:.0f}]')
        if not isinstance(emisores, list) or not (1 <= len(emisores)
                                                  <= MAX_EMISORES):
            raise ValueError(f'emisores: lista de 1 a {MAX_EMISORES}')
        em = []
        for i, e in enumerate(emisores):
            if not isinstance(e, dict):
                raise ValueError(f'emisor {i} debe ser un objeto')
            x, y = _punto([e.get('x'), e.get('y')], f'emisor {i}')
            radio = _num(e.get('radio', 0.05), 'radio')
            tasa = _num(e.get('tasa', 1.0), 'tasa')
            if not (0.01 <= radio <= 0.3 and 0 < tasa <= 10):
                raise ValueError(f'emisor {i}: radio en [0,01, 0,3], '
                                 'tasa en (0, 10]')
            em.append((x, y, radio, tasa))
        sondas = [_punto(p, f'sonda {i}')
                  for i, p in enumerate(puntos_sonda or [])]
        if zona is not None:
            if not isinstance(zona, (list, tuple)) or len(zona) != 4:
                raise ValueError('zona debe ser [xmin, xmax, ymin, ymax]')
            zona = [_num(v, 'zona') for v in zona]
            if not (-1 <= zona[0] < zona[1] <= 1
                    and -1 <= zona[2] < zona[3] <= 1):
                raise ValueError('zona fuera del dominio o vacia')
        with self._lock:
            self._exigir_escena()
            # Limpiar humo previo recreando la instancia:
            # fluido_fijar_humo solo sube el valor, no puede borrar.
            self._lib.fluido_destruir(self._f)
            self._f = self._lib.fluido_crear(self._pesos.encode(),
                                             self.rejilla)
            if not self._f:
                raise RuntimeError('fluido_crear fallo al recrear')
            self._aplicar_escena()
            G = self.rejilla
            xs = np.linspace(-1, 1, G)
            # dt=1/20: la difusion escala con dt (0.9.1) y masa/centro
            # difieren <3% frente a 1/60, con ~2,5x menos coste porque
            # fluido_paso recalcula el campo en cada llamada.
            dt = 1.0 / 20.0
            for _ in range(int(seg / dt)):
                for x, y, radio, tasa in em:
                    self._lib.fluido_emitir_por_segundo(
                        self._f, x, y, radio, tasa, dt)
                self._lib.fluido_paso(self._f, dt)
            conc_cruda = np.array([[self._lib.fluido_humo(
                self._f, float(x), float(y)) for y in xs] for x in xs])
            # El transporte puede dar negativos por sobreoscilacion de
            # la difusion sigma en gradientes fuertes: se recortan para
            # el resumen y se declara el minimo crudo.
            conc = np.maximum(conc_cruda, 0.0)
            celda = (2.0 / (G - 1)) ** 2
            masa = float(conc.sum() * celda)
            X, Y = np.meshgrid(xs, xs, indexing='ij')
            if conc.sum() > 1e-9:
                cx = float((conc * X).sum() / conc.sum())
                cy = float((conc * Y).sum() / conc.sum())
                umbral = 0.05 * conc.max()
                alcance_x = float(X[conc > umbral].max())
                # Pico interior: en las esquinas de salida el humo se
                # acumula por artefacto de borde del transporte.
                interior = conc[6:-6, 6:-6]
                i_max = np.unravel_index(np.argmax(interior),
                                         interior.shape)
                pico = [round(float(xs[i_max[0] + 6]), 3),
                        round(float(xs[i_max[1] + 6]), 3)]
            else:
                cx = cy = alcance_x = 0.0
                pico = None
            masa_zona = None
            if zona is not None:
                en_zona = (X >= zona[0]) & (X <= zona[1]) & \
                          (Y >= zona[2]) & (Y <= zona[3])
                masa_zona = round(float(conc[en_zona].sum() * celda), 5)
            return self._respuesta(
                t0, segundos=seg, masa_total=round(masa, 4),
                masa_en_zona=masa_zona, zona=zona,
                centro_de_masa=[round(cx, 3), round(cy, 3)],
                alcance_x=round(alcance_x, 3),
                concentracion_maxima=round(float(conc.max()), 4),
                punto_maximo=pico,
                sondas=[{'x': x, 'y': y,
                         'concentracion': round(max(0.0, float(
                             self._lib.fluido_humo(self._f, x, y))), 6)}
                        for x, y in sondas],
                concentracion_minima_cruda=round(
                    float(conc_cruda.min()), 4),
                nota='concentracion en unidades del motor (emision '
                     'tasa=1/s); masa = integral sobre el dominio')

    # ---------- planificacion (MPPI / hibrido del experimento) ----------
    def _coste_rollout(self, p, seqs, objetivo, fin, t_ini,
                       lam_tiempo=0.05, w_energia=0.002):
        K, H, _ = seqs.shape
        cand = np.repeat(p[None, :], K, 0)
        coste = np.zeros(K)
        dmin_obj = np.full(K, 9.0)
        for h in range(H):
            a = seqs[:, h]
            cand = cand + DT * (a + DRAG * self._viento(cand))
            d = sdf_obstaculos(cand, self.obs, t=t_ini + (h + 1) * DT)
            dg = np.linalg.norm(cand - objetivo, axis=1)
            dmin_obj = np.minimum(dmin_obj, dg)
            coste += 0.01 * dg + w_energia * np.sum(a ** 2, 1)
            coste += lam_tiempo * (dg > 0.10)
            coste += np.where(d < R_AG + 0.02,
                              50.0 * (R_AG + 0.10 - d), 0.0)
            coste += np.where(np.abs(cand) > 0.98, 5.0, 0.0).sum(1)
        coste += dmin_obj + 0.3 * np.linalg.norm(cand - objetivo, axis=1)
        if np.linalg.norm(objetivo - fin) > 1e-9:
            coste += 0.1 * np.linalg.norm(cand - fin, axis=1)
        return coste

    def _astar(self, ini, fin, G=64):
        xs = np.linspace(-1, 1, G)
        X, Y = np.meshgrid(xs, xs, indexing='ij')
        libre = sdf_obstaculos(np.stack([X, Y], -1), self.obs) > 0.06
        def nodo(p):
            return (int(np.argmin(abs(xs - p[0]))),
                    int(np.argmin(abs(xs - p[1]))))
        a, b = nodo(ini), nodo(fin)
        if not libre[a] or not libre[b]:
            return None
        dist, prev, pq = {a: 0.0}, {}, [(0.0, a)]
        while pq:
            _, cur = heapq.heappop(pq)
            if cur == b:
                break
            for di in (-1, 0, 1):
                for dj in (-1, 0, 1):
                    if di == dj == 0:
                        continue
                    nb = (cur[0] + di, cur[1] + dj)
                    if not (0 <= nb[0] < G and 0 <= nb[1] < G) \
                            or not libre[nb]:
                        continue
                    nd = dist[cur] + math.hypot(di, dj)
                    if nd < dist.get(nb, 1e9):
                        dist[nb], prev[nb] = nd, cur
                        heapq.heappush(pq, (nd + math.hypot(
                            nb[0] - b[0], nb[1] - b[1]), nb))
        if b not in dist:
            return None
        ruta, cur = [], b
        while cur != a:
            ruta.append([xs[cur[0]], xs[cur[1]]])
            cur = prev[cur]
        return np.array(ruta[::-1] + [list(fin)])

    def planificar_ruta(self, inicio, objetivo, modo='rapido'):
        """Ruta de un agente (dron) con arrastre del viento.
        modo rapido: MPPI H=8 K=64 (exito 0,99-1,00, energia 0,59 en
        el experimento). modo economico: hibrido A*+MPC (energia 0,39,
        mas pasos). La ruta se simula en el campo de HexaTitan; en el
        mundo real el campo difiere segun la incertidumbre declarada."""
        t0 = time.perf_counter()
        ini = np.array(_punto(inicio, 'inicio'))
        fin = np.array(_punto(objetivo, 'objetivo'))
        if modo not in ('rapido', 'economico'):
            raise ValueError("modo debe ser 'rapido' o 'economico'")
        with self._lock:
            self._exigir_escena()
            for nombre, p in (('inicio', ini), ('objetivo', fin)):
                if float(sdf_obstaculos(p, self.obs)) < R_AG:
                    raise ValueError(f'{nombre} esta dentro de un '
                                     'obstaculo o pegado a el')
            ruta_astar = self._astar(ini, fin) if modo == 'economico' \
                else None
            if modo == 'economico' and ruta_astar is None:
                raise ValueError('A* no encuentra paso geometrico: '
                                 'objetivo inalcanzable en esta escena')
            rng = np.random.default_rng(1)
            H, K = 8, 64
            plan = np.zeros((H, 2)); plan[:, 0] = VMAX * 0.7
            p, energia, dmin = ini.copy(), 0.0, 9.0
            tray = [p.copy()]
            exito = colision = False
            pasos = MAXP
            movil = any(o['vx'] or o['vy'] for o in self.obs)
            for paso in range(MAXP):
                t = paso * DT
                if movil and paso % 5 == 0:
                    self._aplicar_escena(t)   # campo actualizado
                elif paso == 0:
                    self._aplicar_escena()
                if modo == 'economico':
                    d = np.linalg.norm(ruta_astar - p, axis=1)
                    i = int(np.argmin(d))
                    j = i
                    while j < len(ruta_astar) - 1 and \
                            np.linalg.norm(ruta_astar[j] - p) < 0.35:
                        j += 1
                    objetivo_roll = ruta_astar[j]
                    lam_t, w_en = 0.0, 0.02
                else:
                    objetivo_roll, lam_t, w_en = fin, 0.05, 0.002
                ruido = rng.standard_normal((K, H, 2)) * 0.35
                seq = plan[None] + ruido
                seq[0] = plan
                n = np.linalg.norm(seq, axis=2, keepdims=True)
                seq = seq * np.minimum(1.0, VMAX / (n + 1e-12))
                coste = self._coste_rollout(p, seq, objetivo_roll, fin, t,
                                            lam_tiempo=lam_t,
                                            w_energia=w_en)
                w = np.exp(-(coste - coste.min()) / 0.05)
                w /= w.sum()
                plan = np.sum(w[:, None, None] * seq, 0)
                a = plan[0].copy()
                plan = np.vstack([plan[1:], plan[-1:]])
                na = np.linalg.norm(a)
                if na > VMAX:
                    a = a * VMAX / na
                energia += float(a @ a) * DT
                p = p + DT * (a + DRAG * self._viento(p)[0])
                tray.append(p.copy())
                d_act = float(sdf_obstaculos(p, self.obs, t=t + DT))
                dmin = min(dmin, d_act)
                if d_act < R_AG or np.any(np.abs(p) > 0.99):
                    colision, pasos = True, paso + 1
                    break
                if np.linalg.norm(p - fin) < 0.08:
                    exito, pasos = True, paso + 1
                    break
            tray = np.array(tray)
            idx = np.linspace(0, len(tray) - 1,
                              min(len(tray), 40)).astype(int)
            return self._respuesta(
                t0, modo=modo, exito=exito, colision=colision,
                pasos=pasos, tiempo_s=round(pasos * DT, 2),
                energia=round(energia, 3),
                distancia_minima_obstaculo=round(dmin, 3),
                ruta=[[round(float(x), 3), round(float(y), 3)]
                      for x, y in tray[idx]],
                nota='ruta simulada en el campo HexaTitan; en el '
                     'experimento contra solver MPPI dio exito '
                     '0,99-1,00 y el hibrido energia 0,39')

    def evaluar_seguridad(self, punto=None, ruta=None):
        """Seguridad de un punto o de una ruta [[x,y],...]: distancia
        exacta a obstaculos, viento y veredicto con margen."""
        t0 = time.perf_counter()
        if (punto is None) == (ruta is None):
            raise ValueError('dar exactamente uno: punto o ruta')
        if punto is not None:
            pts = [_punto(punto)]
        else:
            if not isinstance(ruta, list) or not (1 <= len(ruta)
                                                  <= MAX_PUNTOS):
                raise ValueError('ruta: lista de 1 a '
                                 f'{MAX_PUNTOS} puntos')
            pts = [_punto(p, f'ruta[{i}]') for i, p in enumerate(ruta)]
        with self._lock:
            self._exigir_escena()
            self._aplicar_escena()
            arr = np.array(pts)
            d = sdf_obstaculos(arr, self.obs)
            v = self._viento(arr)
            rap = np.hypot(v[:, 0], v[:, 1])
            dmin = float(d.min())
            rmse = ERROR_CAMPO.get(len(self.obs), 0.362)
            margen = R_AG + 0.5 * rmse * DT * 8   # deriva por error
            if dmin < R_AG:
                veredicto = 'colision: dentro del radio del agente'
            elif dmin < margen + 0.05:
                veredicto = 'riesgo: margen escaso para el error de campo'
            else:
                veredicto = 'seguro con el margen del error de campo'
            return self._respuesta(
                t0, veredicto=veredicto,
                distancia_minima=round(dmin, 3),
                punto_mas_riesgoso=[round(float(arr[int(np.argmin(d)), 0]), 3),
                                    round(float(arr[int(np.argmin(d)), 1]), 3)],
                viento_maximo=round(float(rap.max()), 3),
                viento_medio=round(float(rap.mean()), 3),
                margen_exigido=round(margen + 0.05, 3))

    # ---------- herramientas de decision (comparar/optimizar/zona) ----------
    # Idea de Didac (2026-12-21): pasar de medir a decidir. Todas
    # restauran la escena base al terminar y declaran coste e
    # incertidumbre; el optimo es de la busqueda, no global garantizado.
    def _escena_como_entrada(self):
        obs = []
        for o in self.obs:
            d = {'tipo': o['tipo'], 'cx': o['cx'], 'cy': o['cy'],
                 'vx': o['vx'], 'vy': o['vy']}
            if o['tipo'] == 'circulo':
                d['radio'] = o['ax']
            else:
                d.update(ax=o['ax'], ay=o['ay'], angulo=o['angulo'])
            obs.append(d)
        return obs, self.re

    def _restaurar_escena(self, obs_entrada, re):
        self.fijar_escena(copy.deepcopy(obs_entrada), re)

    @staticmethod
    def _sentido_metrica(metrica):
        sentido = metrica.get('sentido')
        if sentido is not None:
            if sentido not in ('minimizar', 'maximizar'):
                raise ValueError("sentido debe ser minimizar o maximizar")
            return sentido
        return 'maximizar' if metrica.get('tipo') in (
            'distancia_minima_ruta', 'distancia_segura_punto') \
            else 'minimizar'

    def _evaluar_metrica(self, metrica, emisores=None):
        """Valor numerico de la metrica en la escena ya fijada.
        Devuelve (valor o None si no hay exito, detalle dict)."""
        if not isinstance(metrica, dict):
            raise ValueError('metrica debe ser un objeto {tipo, ...}')
        tipo = metrica.get('tipo')
        em = emisores if emisores is not None else metrica.get('emisores')
        if tipo in ('concentracion_sonda', 'masa_zona'):
            if em is None:
                raise ValueError(f'metrica {tipo} necesita emisores')
            seg = metrica.get('segundos', 5.0)
            if tipo == 'concentracion_sonda':
                sonda = metrica.get('sonda')
                if sonda is None:
                    raise ValueError('concentracion_sonda necesita sonda')
                r = self.simular_humo(em, seg, [sonda])
                return r['sondas'][0]['concentracion'], \
                    {'masa_total': r['masa_total']}
            r = self.simular_humo(em, seg, zona=metrica.get('zona'))
            return r['masa_en_zona'], {'masa_total': r['masa_total']}
        if tipo == 'velocidad_punto':
            r = self.consultar_campo([metrica.get('punto')])
            comp = metrica.get('componente', 'rapidez')
            if comp not in ('rapidez', 'vx', 'vy'):
                raise ValueError('componente debe ser rapidez, vx o vy')
            return r['puntos'][0][comp], {}
        if tipo in ('energia_ruta', 'distancia_minima_ruta'):
            r = self.planificar_ruta(metrica.get('inicio'),
                                     metrica.get('objetivo'),
                                     metrica.get('modo', 'rapido'))
            detalle = {'exito': r['exito'], 'pasos': r['pasos'],
                       'energia': r['energia'],
                       'distancia_minima_obstaculo':
                           r['distancia_minima_obstaculo']}
            if not r['exito']:
                return None, detalle
            return (r['energia'] if tipo == 'energia_ruta'
                    else r['distancia_minima_obstaculo']), detalle
        if tipo == 'distancia_segura_punto':
            r = self.evaluar_seguridad(punto=metrica.get('punto'))
            return r['distancia_minima'], {'veredicto': r['veredicto']}
        raise ValueError(f'tipo de metrica desconocido: {tipo!r}; '
                         'validos: concentracion_sonda, masa_zona, '
                         'velocidad_punto, energia_ruta, '
                         'distancia_minima_ruta, distancia_segura_punto')

    def comparar_escenarios(self, variantes, metrica):
        """Compara la escena base con variantes (cambios de obstaculos,
        Reynolds o emisores) en una metrica. Devuelve tabla ordenada
        segun el sentido de la metrica, con diferencias frente a base.
        Limite: 8 variantes; con metrica de humo cada una cuesta ~1 s."""
        t0 = time.perf_counter()
        if not isinstance(variantes, list) or \
                not (1 <= len(variantes) <= MAX_VARIANTES):
            raise ValueError(f'variantes: lista de 1 a {MAX_VARIANTES} '
                             '(cada variante con humo cuesta ~1 s)')
        sentido = self._sentido_metrica(metrica)
        with self._lock:
            self._exigir_escena()
            obs_base, re_base = self._escena_como_entrada()
            filas = []
            try:
                valor, detalle = self._evaluar_metrica(metrica)
                filas.append({'nombre': 'base', 'valor': valor,
                              'detalle': detalle})
                for i, v in enumerate(variantes):
                    if not isinstance(v, dict):
                        raise ValueError(f'variante {i} debe ser objeto')
                    nombre = str(v.get('nombre', f'variante_{i + 1}'))
                    self.fijar_escena(
                        v.get('obstaculos', copy.deepcopy(obs_base)),
                        v.get('reynolds', re_base))
                    valor, detalle = self._evaluar_metrica(
                        metrica, emisores=v.get('emisores'))
                    filas.append({'nombre': nombre, 'valor': valor,
                                  'detalle': detalle})
            finally:
                self._restaurar_escena(obs_base, re_base)
            base = filas[0]['valor']
            for f in filas:
                f['diferencia_frente_a_base'] = None if (
                    f['valor'] is None or base is None) else \
                    round(f['valor'] - base, 5)
                f['diferencia_pct'] = None if (
                    f['valor'] is None or not base) else \
                    round(100.0 * (f['valor'] - base) / abs(base), 2)
            signo = 1 if sentido == 'minimizar' else -1
            filas.sort(key=lambda f: (f['valor'] is None,
                                      signo * (f['valor'] or 0.0)))
            return self._respuesta(
                t0, metrica=metrica.get('tipo'), sentido=sentido,
                tabla=filas, mejor=filas[0]['nombre'],
                limite_variantes=MAX_VARIANTES,
                nota='valor None = la ruta no tuvo exito en esa '
                     'variante; diferencias frente a la escena base; '
                     'escena base restaurada al terminar')

    def optimizar(self, parametro, metrica, rango,
                  max_evaluaciones=19):
        """Busca el mejor valor de un parametro para la metrica:
        busqueda gruesa (9 puntos) + refinado local (2 rondas).
        parametro: {tipo: angulo_obstaculo|posicion_barrera_x|
        posicion_barrera_y|posicion_emisor_x|posicion_emisor_y,
        indice}. Es el optimo de la busqueda en el rango, NO un
        optimo global garantizado. Presupuesto declarado."""
        t0 = time.perf_counter()
        if not isinstance(parametro, dict):
            raise ValueError('parametro debe ser un objeto {tipo, indice}')
        tipo_p = parametro.get('tipo')
        if tipo_p not in ('angulo_obstaculo', 'posicion_barrera_x',
                          'posicion_barrera_y', 'posicion_emisor_x',
                          'posicion_emisor_y'):
            raise ValueError(f'tipo de parametro desconocido: {tipo_p!r}')
        indice = parametro.get('indice', 0)
        if isinstance(indice, bool) or not isinstance(indice, int) \
                or indice < 0:
            raise ValueError('indice debe ser un entero >= 0')
        if not isinstance(rango, (list, tuple)) or len(rango) != 2:
            raise ValueError('rango debe ser [minimo, maximo]')
        lo, hi = _num(rango[0], 'rango[0]'), _num(rango[1], 'rango[1]')
        if not lo < hi:
            raise ValueError('rango vacio: minimo debe ser < maximo')
        if tipo_p != 'angulo_obstaculo' and not (-1 <= lo and hi <= 1):
            raise ValueError('rango de posicion fuera del dominio [-1,1]')
        if isinstance(max_evaluaciones, bool) or \
                not isinstance(max_evaluaciones, int) or \
                not (5 <= max_evaluaciones <= MAX_EVALUACIONES_OPT):
            raise ValueError(f'max_evaluaciones entero en [5, '
                             f'{MAX_EVALUACIONES_OPT}]')
        sentido = self._sentido_metrica(metrica)
        with self._lock:
            self._exigir_escena()
            obs_base, re_base = self._escena_como_entrada()
            if tipo_p.startswith(('angulo', 'posicion_barrera')):
                if indice >= len(obs_base):
                    raise ValueError(f'indice {indice} sin obstaculo '
                                     f'(hay {len(obs_base)})')
                if tipo_p == 'angulo_obstaculo' and \
                        obs_base[indice]['tipo'] != 'rectangulo':
                    raise ValueError('angulo_obstaculo solo para '
                                     'rectangulos')
            emisores_base = metrica.get('emisores') \
                if isinstance(metrica, dict) else None
            if tipo_p.startswith('posicion_emisor'):
                if not emisores_base or indice >= len(emisores_base):
                    raise ValueError('posicion_emisor necesita emisores '
                                     'en la metrica y un indice valido')
            cache = {}

            def evaluar(valor):
                clave = round(float(valor), 6)
                if clave in cache:
                    return cache[clave]
                obs = copy.deepcopy(obs_base)
                em = copy.deepcopy(emisores_base)
                if tipo_p == 'angulo_obstaculo':
                    obs[indice]['angulo'] = float(valor)
                elif tipo_p == 'posicion_barrera_x':
                    obs[indice]['cx'] = float(valor)
                elif tipo_p == 'posicion_barrera_y':
                    obs[indice]['cy'] = float(valor)
                elif tipo_p == 'posicion_emisor_x':
                    em[indice]['x'] = float(valor)
                else:
                    em[indice]['y'] = float(valor)
                self.fijar_escena(obs, re_base)
                v, _ = self._evaluar_metrica(metrica, emisores=em)
                cache[clave] = v
                return v

            def clave_orden(item):
                valor = item[1]
                if valor is None:
                    return (1, 0.0)
                return (0, valor if sentido == 'minimizar' else -valor)

            try:
                candidatos = [float(v) for v in np.linspace(lo, hi, 9)]
                for v in candidatos:
                    if len(cache) >= max_evaluaciones:
                        break
                    evaluar(v)
                paso = (hi - lo) / 8.0
                for _ in range(2):
                    mejor_v = min(cache.items(), key=clave_orden)[0]
                    paso /= 2.0
                    for v in np.linspace(mejor_v - paso, mejor_v + paso,
                                         5):
                        if len(cache) >= max_evaluaciones:
                            break
                        if lo <= v <= hi:
                            evaluar(float(v))
            finally:
                self._restaurar_escena(obs_base, re_base)
            curva = [{'valor_parametro': k, 'valor_metrica': v}
                     for k, v in sorted(cache.items())]
            mejor_v, mejor_m = min(cache.items(), key=clave_orden)
            return self._respuesta(
                t0, parametro=tipo_p, indice=indice, rango=[lo, hi],
                metrica=metrica.get('tipo'), sentido=sentido,
                mejor_valor_parametro=mejor_v, mejor_valor_metrica=mejor_m,
                evaluaciones=len(cache),
                presupuesto_maximo=max_evaluaciones, curva=curva,
                nota='optimo de la busqueda gruesa+refinado en el rango '
                     'declarado, no optimo global garantizado; con '
                     'metrica de humo cada evaluacion cuesta ~1 s; '
                     'escena base restaurada al terminar')

    def zona_segura(self, emisores, segundos=10.0, umbral=0.01,
                    n_sondas=9):
        """Tiempo de llegada del humo de un escape a una rejilla de
        sondas y puntos que quedan limpios tras T segundos.
        umbral de concentracion arbitrario y declarado: cambiarlo
        cambia los tiempos. Devuelve mapa resumido y mejores puntos."""
        t0 = time.perf_counter()
        seg = _num(segundos, 'segundos')
        if not (0.1 <= seg <= SEG_MAX):
            raise ValueError(f'segundos en [0,1, {SEG_MAX:.0f}]')
        umb = _num(umbral, 'umbral')
        if not (0 < umb <= 1.0):
            raise ValueError('umbral en (0, 1]')
        if isinstance(n_sondas, bool) or not isinstance(n_sondas, int) \
                or not (3 <= n_sondas <= MAX_SONDAS_ZONA):
            raise ValueError(f'n_sondas entero en [3, {MAX_SONDAS_ZONA}]')
        if not isinstance(emisores, list) or not (1 <= len(emisores)
                                                  <= MAX_EMISORES):
            raise ValueError(f'emisores: lista de 1 a {MAX_EMISORES}')
        em = []
        for i, e in enumerate(emisores):
            if not isinstance(e, dict):
                raise ValueError(f'emisor {i} debe ser un objeto')
            x, y = _punto([e.get('x'), e.get('y')], f'emisor {i}')
            radio = _num(e.get('radio', 0.05), 'radio')
            tasa = _num(e.get('tasa', 1.0), 'tasa')
            if not (0.01 <= radio <= 0.3 and 0 < tasa <= 10):
                raise ValueError(f'emisor {i}: radio en [0,01, 0,3], '
                                 'tasa en (0, 10]')
            em.append((x, y, radio, tasa))
        with self._lock:
            self._exigir_escena()
            obs_base, re_base = self._escena_como_entrada()
            try:
                self._lib.fluido_destruir(self._f)
                self._f = self._lib.fluido_crear(self._pesos.encode(),
                                                 self.rejilla)
                if not self._f:
                    raise RuntimeError('fluido_crear fallo al recrear')
                self._aplicar_escena()
                ejes = np.linspace(-0.9, 0.9, n_sondas)
                sondas = [(float(x), float(y)) for y in ejes
                          for x in ejes]
                d_obs = sdf_obstaculos(np.array(sondas), self.obs)
                llegada = [None] * len(sondas)
                dt = 1.0 / 20.0
                pasos = int(seg / dt)
                for paso in range(1, pasos + 1):
                    for x, y, radio, tasa in em:
                        self._lib.fluido_emitir_por_segundo(
                            self._f, x, y, radio, tasa, dt)
                    self._lib.fluido_paso(self._f, dt)
                    for i, (x, y) in enumerate(sondas):
                        if llegada[i] is None and d_obs[i] >= 0 and \
                                self._lib.fluido_humo(self._f, x, y) > umb:
                            llegada[i] = round(paso * dt, 2)
                conc_final = [round(max(0.0, float(
                    self._lib.fluido_humo(self._f, x, y))), 6)
                    for x, y in sondas]
            finally:
                self._restaurar_escena(obs_base, re_base)
            puntos = []
            for i, (x, y) in enumerate(sondas):
                puntos.append({
                    'x': round(x, 3), 'y': round(y, 3),
                    'tiempo_llegada_s': llegada[i],
                    'limpio_tras_T': bool(llegada[i] is None and d_obs[i] >= 0),
                    'dentro_de_obstaculo': bool(d_obs[i] < 0),
                    'concentracion_final': conc_final[i]})
            limpios = [p for p in puntos if p['limpio_tras_T']]
            ex, ey = em[0][0], em[0][1]
            limpios.sort(key=lambda p: -math.hypot(p['x'] - ex,
                                                   p['y'] - ey))
            if limpios:
                mejores = limpios[:5]
            else:
                alcanzados = [p for p in puntos
                              if p['tiempo_llegada_s'] is not None]
                alcanzados.sort(key=lambda p: -p['tiempo_llegada_s'])
                mejores = alcanzados[:5]
            return self._respuesta(
                t0, segundos=seg, umbral_concentracion=umb,
                n_sondas_por_eje=n_sondas, n_puntos=len(puntos),
                n_limpios=len(limpios), mejores_puntos_seguros=mejores,
                mapa=puntos,
                nota='umbral arbitrario declarado: otro umbral da '
                     'otros tiempos; tiempo_llegada null = el humo no '
                     'supero el umbral en T segundos; concentracion '
                     'en unidades del motor; escena base restaurada')

    # ---------- herramientas 3D (prototipo fase 2, elegidas por
    # Didac el 2026-12-21) ----------
    # Red red3d_f2_s0 en numpy (sin torch), mezcla multi por SDF
    # tau=0,25. Limites: un obstaculo entrenado (multi por mezcla),
    # Galileo 3D fase 3, suelo y=-1, entrada uniforme, campo
    # estacionario, p relativa (sin presion/temperatura absolutas).
    def _incertidumbre3d(self):
        if len(self.obs3d) >= 2:
            rmse, clase = ERROR3D['multi'], 'multi-obstaculo por mezcla'
        elif self.obs3d and self.obs3d[0]['tipo'] == 'capsula':
            rmse, clase = ERROR3D['capsula'], 'capsula'
        elif self.obs3d and self.obs3d[0]['tipo'] == 'caja' and \
                (abs(self.obs3d[0]['pitch']) > 1e-9
                 or abs(self.obs3d[0]['roll']) > 1e-9):
            rmse = ERROR3D['caja_pitch_roll']
            clase = 'caja con pitch/roll (tipo debil)'
        else:
            rmse, clase = ERROR3D['general'], 'general (ciego fase 2)'
        if any(o.get('vx') or o.get('vy') or o.get('vz')
               for o in self.obs3d):
            rmse = max(rmse, ERROR3D.get('galileo', rmse))
            clase += ' + Galileo 3D (obstaculo movil)'
        aviso = (f'3D fase 2/3: RMSE u {rmse} frente al solver '
                 f'({clase}); suelo y=-1, entrada uniforme')
        if len(self.obs3d) > 2:
            aviso += '; con mas de 2 obstaculos el error no esta medido'
        return {'error_campo_rmse_u': rmse, 'clase': clase,
                'aviso': aviso}

    def _respuesta3d(self, t0, **kw):
        r = {'dominio': '[-1,1]^3, suelo y=-1, entrada uniforme u=1, '
                        '3D prototipo fase 2',
             'ms': round((time.perf_counter() - t0) * 1e3, 3),
             'incertidumbre': self._incertidumbre3d()}
        r.update(kw)
        return r

    def _exigir_escena3d(self):
        if not self._escena3d_fijada:
            raise ValueError('primero hay que llamar fijar_escena_3d')

    def _campo3d_uno(self, puntos, o, t=0.0):
        """vx,vy,vz,p de la red para UN obstaculo + su SDF.
        Con velocidad, Galileo 3D como en el motor C: entradas en
        el marco canonico del flujo relativo y salida
        u = V + esc*Q*u_canonica, p = esc^2*p_canonica."""
        if self._red3d is None:
            if not os.path.exists(PESOS3D):
                raise RuntimeError(f'no existen los pesos 3D {PESOS3D}')
            self._red3d = _cargar_red3d(PESOS3D)
        p = np.atleast_2d(np.asarray(puntos, float))
        oo = _obs_en_t(o, t)
        sdf, n, loc = _sdf_normal3(p, oo)
        tipo = o['tipo']
        vel = np.array([o.get('vx', 0.0), o.get('vy', 0.0),
                        o.get('vz', 0.0)])
        if not vel.any():
            pc, nc, ang, re_ef = p, n, (o['yaw'], o['pitch'],
                                        o['roll']), self.re3d
            Q, esc = None, 1.0
        else:
            Q, esc, ang, vel = _galileo3(o)
            c = np.array([oo['cx'], oo['cy'], oo['cz']])
            pc = c + (p - c) @ Q
            nc = n @ Q
            re_ef = min(300.0, max(30.0, self.re3d * esc))
        inp = np.stack([
            pc[:, 0], pc[:, 1], pc[:, 2], np.zeros(len(p)),
            np.full(len(p), (re_ef - 250.0) / 250.0),
            np.clip(sdf, -1, 1), nc[:, 0], nc[:, 1], nc[:, 2],
            np.full(len(p), 1.0 if tipo == 'esfera' else 0.0),
            np.full(len(p), 1.0 if tipo == 'caja' else 0.0),
            np.full(len(p), o['ax']), np.full(len(p), o['ay']),
            np.full(len(p), o['az']),
            np.full(len(p), ang[0]), np.full(len(p), ang[1]),
            np.full(len(p), ang[2]),
            0.5 * loc[:, 0], 0.5 * loc[:, 1], 0.5 * loc[:, 2]], axis=1)
        out = _eco3d(self._red3d, inp).astype(float)
        if Q is not None:
            out[:, :3] = vel + esc * (out[:, :3] @ Q.T)
            out[:, 3] = esc * esc * out[:, 3]
            # correccion de capa de suelo, como el motor C
            out[:, :3] -= vel * np.exp(
                -(p[:, 1] + 1) / 0.12)[:, None]
        return out, sdf

    def _campo3d(self, puntos, t=0.0):
        """Campo 3D con mezcla multi exp(-sdf/tau) (fase 2),
        Galileo 3D por obstaculo y proyeccion dura: dentro del
        solido la velocidad es la del obstaculo mas cercano,
        cero bajo el suelo. Devuelve (N,4) y SDF exacta (N,)."""
        p = np.atleast_2d(np.asarray(puntos, float))
        if not self.obs3d:
            out = np.zeros((len(p), 4))
            out[:, 0] = 1.0
            return out, np.full(len(p), 9.0)
        campos, sdfs = [], []
        for o in self.obs3d:
            c, sd = self._campo3d_uno(p, o, t)
            campos.append(c)
            sdfs.append(sd)
        sdfs = np.stack(sdfs, axis=1)
        sdf = sdfs.min(axis=1)
        if len(campos) == 1:
            out = campos[0]
        else:
            w = np.exp(-np.maximum(sdfs, 0) / TAU_MEZCLA3D)
            w = w / w.sum(axis=1, keepdims=True)
            out = np.sum(np.stack(campos, axis=1)
                         * w[:, :, None], axis=1)
        out = out.copy()
        dentro = sdf < 0
        if dentro.any():
            cerca = np.argmin(sdfs, axis=1)
            vels = np.array([[o.get('vx', 0.0), o.get('vy', 0.0),
                              o.get('vz', 0.0)]
                             for o in self.obs3d])
            out[dentro, :3] = vels[cerca[dentro]]
        out[p[:, 1] <= -0.999, :3] = 0.0   # suelo sin deslizamiento
        return out, sdf

    def fijar_escena_3d(self, obstaculos, reynolds=120.0):
        """obstaculos: [{tipo: esfera|caja|capsula, cx,cy,cz,
        radio | ax,ay,az (capsula: radio y ay=semialtura total),
        yaw,pitch,roll, vx,vy,vz opcionales}]. En suelo (base en
        y=-1) o suspendidos. reynolds en [30, 300] (rango
        entrenado; fuera se rechaza). Velocidad del obstaculo con
        Galileo 3D (fase 3), |V| <= 1 validado contra solver."""
        t0 = time.perf_counter()
        if not isinstance(obstaculos, list) or \
                len(obstaculos) > MAX_OBS3D:
            raise ValueError(f'obstaculos debe ser una lista de hasta '
                             f'{MAX_OBS3D} (multi medido con 2)')
        re = _num(reynolds, 'reynolds')
        if not (RE3D_MIN <= re <= RE3D_MAX):
            raise ValueError(f'Reynolds {re} fuera del rango entrenado '
                             f'[{RE3D_MIN:.0f}, {RE3D_MAX:.0f}]; no se '
                             'extrapola')
        obs, avisos = [], []
        for i, o in enumerate(obstaculos):
            if not isinstance(o, dict):
                raise ValueError(f'obstaculo {i} debe ser un objeto')
            tipo = o.get('tipo')
            if tipo not in ('esfera', 'caja', 'capsula'):
                raise ValueError(f'obstaculo {i}: tipo debe ser esfera, '
                                 f'caja o capsula, no {tipo!r}')
            vx = _num(o.get('vx', 0.0), 'vx')
            vy = _num(o.get('vy', 0.0), 'vy')
            vz = _num(o.get('vz', 0.0), 'vz')
            if math.sqrt(vx * vx + vy * vy + vz * vz) > VEL_MAX_OBS:
                raise ValueError(f'obstaculo {i}: |velocidad| mayor '
                                 f'que {VEL_MAX_OBS} (Galileo 3D no '
                                 'validado ahi)')
            cx, cy, cz = _punto3([o.get('cx'), o.get('cy'),
                                  o.get('cz')], f'obstaculo {i}')
            yaw = _num(o.get('yaw', 0.0), 'yaw')
            pitch = _num(o.get('pitch', 0.0), 'pitch')
            roll = _num(o.get('roll', 0.0), 'roll')
            if tipo == 'esfera':
                r = _num(o.get('radio'), 'radio')
                if not (0.05 <= r <= 0.45):
                    raise ValueError(f'obstaculo {i}: radio en '
                                     '[0,05, 0,45]')
                ax = ay = az = r
                yaw = pitch = roll = 0.0
            elif tipo == 'capsula':
                r = _num(o.get('radio'), 'radio')
                ay = _num(o.get('ay'), 'ay')
                if not (0.05 <= r <= 0.35 and r <= ay <= 0.6):
                    raise ValueError(f'obstaculo {i}: capsula radio en '
                                     '[0,05, 0,35] y ay (semialtura '
                                     'total) en [radio, 0,6]')
                ax = az = r
            else:
                ax = _num(o.get('ax'), 'ax')
                ay = _num(o.get('ay'), 'ay')
                az = _num(o.get('az'), 'az')
                if not (0.05 <= ax <= 0.4 and 0.05 <= ay <= 0.6
                        and 0.05 <= az <= 0.45):
                    raise ValueError(f'obstaculo {i}: semiejes caja ax '
                                     '[0,05,0,4], ay [0,05,0,6], az '
                                     '[0,05,0,45]')
            lim_ang = 0.7
            lim_pr = 0.6 if tipo == 'caja' else 0.7
            if abs(yaw) > lim_ang or abs(pitch) > lim_pr \
                    or abs(roll) > lim_pr:
                raise ValueError(
                    f'obstaculo {i}: angulos fuera de la envolvente '
                    f'entrenada (yaw +-{lim_ang}, pitch/roll '
                    f'+-{lim_pr} rad)')
            if cy - ay < -1.02:
                raise ValueError(f'obstaculo {i}: penetra el suelo '
                                 'y=-1 (base aproximada cy-ay)')
            if abs(cy - ay + 1.0) > 0.05:
                avisos.append(f'obstaculo {i} suspendido (base '
                              f'aproximada y={cy - ay:.2f})')
            obs.append(dict(tipo=tipo, cx=cx, cy=cy, cz=cz, ax=ax,
                            ay=ay, az=az, yaw=yaw, pitch=pitch,
                            roll=roll, vx=vx, vy=vy, vz=vz))
            if vx or vy or vz:
                avisos.append(f'obstaculo {i} movil: Galileo 3D, '
                              'campo estacionario en su marco; '
                              'con vy el suelo canonico inclinado '
                              'se aproxima por y=-1')
        with self._lock:
            self.obs3d, self.re3d = obs, re
            self._escena3d_fijada = True
            if len(obs) >= 2:
                avisos.append('multi-obstaculo por mezcla SDF '
                              'tau=0,25: la red entreno con uno, '
                              'RMSE u 0,158 medido')
            return self._respuesta3d(
                t0, ok=True, n_obstaculos=len(obs), reynolds=re,
                obstaculos=[{k: round(v, 4) if isinstance(v, float)
                             else v for k, v in o.items()}
                            for o in obs],
                avisos=avisos)

    def consultar_campo_3d(self, puntos):
        """Velocidad 3D (vx,vy,vz), presion relativa y SDF exacta en
        puntos [x,y,z]. vy/vz y el flujo sobre el tejado salen de la
        red fase 2; p es relativa, no presion absoluta."""
        t0 = time.perf_counter()
        if not isinstance(puntos, list) or not (1 <= len(puntos)
                                                 <= MAX_PUNTOS):
            raise ValueError(f'puntos debe ser una lista de 1 a '
                             f'{MAX_PUNTOS} puntos [x, y, z]')
        pts = [_punto3(p, f'punto {i}') for i, p in enumerate(puntos)]
        with self._lock:
            self._exigir_escena3d()
            campo, sdf = self._campo3d(np.array(pts))
            return self._respuesta3d(t0, puntos=[
                {'x': x, 'y': y, 'z': z,
                 'vx': round(float(campo[i, 0]), 4),
                 'vy': round(float(campo[i, 1]), 4),
                 'vz': round(float(campo[i, 2]), 4),
                 'rapidez': round(float(np.linalg.norm(campo[i, :3])), 4),
                 'p_relativa': round(float(campo[i, 3]), 4),
                 'sdf': round(float(sdf[i]), 4),
                 'dentro_de_obstaculo': bool(sdf[i] < 0)}
                for i, (x, y, z) in enumerate(pts)],
                nota='p_relativa en unidades del modelo, no presion '
                     'absoluta; sin temperatura')

    def simular_humo_3d(self, emisores, segundos=5.0,
                        puntos_sonda=None):
        """Humo 3D: transporte semi-lagrangiano en voxeles 32x16x32
        sobre el campo 3D (evaluado una vez, estacionario) con
        difusion leve. Resumen masa/centro/alcance/sondas.
        emisores: [{x,y,z,radio,tasa}]. Transporte del prototipo,
        no validado contra solver: resumen orientativo."""
        t0 = time.perf_counter()
        seg = _num(segundos, 'segundos')
        if not (0.1 <= seg <= 10.0):
            raise ValueError('segundos en [0,1, 10] en 3D')
        if not isinstance(emisores, list) or not (1 <= len(emisores)
                                                  <= MAX_EMISORES):
            raise ValueError(f'emisores: lista de 1 a {MAX_EMISORES}')
        em = []
        for i, e in enumerate(emisores):
            if not isinstance(e, dict):
                raise ValueError(f'emisor {i} debe ser un objeto')
            x, y, z = _punto3([e.get('x'), e.get('y'), e.get('z')],
                              f'emisor {i}')
            radio = _num(e.get('radio', 0.08), 'radio')
            tasa = _num(e.get('tasa', 1.0), 'tasa')
            if not (0.02 <= radio <= 0.3 and 0 < tasa <= 10):
                raise ValueError(f'emisor {i}: radio en [0,02, 0,3], '
                                 'tasa en (0, 10]')
            em.append((x, y, z, radio, tasa))
        sondas = [_punto3(p, f'sonda {i}')
                  for i, p in enumerate(puntos_sonda or [])]
        with self._lock:
            self._exigir_escena3d()
            NX, NY, NZ = 32, 16, 32
            xs = np.linspace(-1, 1, NX)
            ys = np.linspace(-1, 1, NY)
            zs = np.linspace(-1, 1, NZ)
            X, Y, Z = np.meshgrid(xs, ys, zs, indexing='ij')
            pts = np.stack([X, Y, Z], -1).reshape(-1, 3)
            campo, sdf = self._campo3d(pts)
            vel = campo[:, :3].reshape(NX, NY, NZ, 3)
            solido = (sdf < 0).reshape(NX, NY, NZ)
            conc = np.zeros((NX, NY, NZ))
            dt = 0.05
            # indices de retroceso semi-lagrangiano (campo fijo)
            back = pts - dt * campo[:, :3]
            gx = np.clip((back[:, 0] + 1) / 2 * (NX - 1), 0, NX - 1)
            gy = np.clip((back[:, 1] + 1) / 2 * (NY - 1), 0, NY - 1)
            gz = np.clip((back[:, 2] + 1) / 2 * (NZ - 1), 0, NZ - 1)
            x0 = np.floor(gx).astype(int); y0 = np.floor(gy).astype(int)
            z0 = np.floor(gz).astype(int)
            x1 = np.minimum(x0 + 1, NX - 1)
            y1 = np.minimum(y0 + 1, NY - 1)
            z1 = np.minimum(z0 + 1, NZ - 1)
            fx, fy, fz = gx - x0, gy - y0, gz - z0

            def muestrear(c):
                c000 = c[x0, y0, z0]; c100 = c[x1, y0, z0]
                c010 = c[x0, y1, z0]; c110 = c[x1, y1, z0]
                c001 = c[x0, y0, z1]; c101 = c[x1, y0, z1]
                c011 = c[x0, y1, z1]; c111 = c[x1, y1, z1]
                return (((c000 * (1 - fx) + c100 * fx) * (1 - fy)
                         + (c010 * (1 - fx) + c110 * fx) * fy)
                        * (1 - fz)
                        + ((c001 * (1 - fx) + c101 * fx) * (1 - fy)
                           + (c011 * (1 - fx) + c111 * fx) * fy) * fz
                        ).reshape(NX, NY, NZ)

            fuentes = []
            for x, y, z, radio, tasa in em:
                d2 = (X - x) ** 2 + (Y - y) ** 2 + (Z - z) ** 2
                fuentes.append(tasa * np.exp(-d2 / (radio ** 2)))
            for _ in range(int(seg / dt)):
                nueva = muestrear(conc)
                lap = (np.roll(nueva, 1, 0) + np.roll(nueva, -1, 0)
                       + np.roll(nueva, 1, 1) + np.roll(nueva, -1, 1)
                       + np.roll(nueva, 1, 2) + np.roll(nueva, -1, 2)
                       - 6 * nueva)
                nueva = nueva + 0.02 * lap
                for f in fuentes:
                    nueva = nueva + dt * f
                nueva[solido] = 0.0
                nueva[:, 0, :] = 0.0            # suelo
                nueva[0, :, :] = np.minimum(nueva[0, :, :],
                                            nueva[1, :, :])
                conc = np.maximum(nueva, 0.0)
            celda = (2 / (NX - 1)) * (2 / (NY - 1)) * (2 / (NZ - 1))
            masa = float(conc.sum() * celda)
            if conc.sum() > 1e-9:
                centro = [round(float((conc * C).sum() / conc.sum()), 3)
                          for C in (X, Y, Z)]
                umbral = 0.05 * conc.max()
                alcance_x = float(X[conc > umbral].max())
                i_max = np.unravel_index(np.argmax(conc), conc.shape)
                pico = [round(float(xs[i_max[0]]), 3),
                        round(float(ys[i_max[1]]), 3),
                        round(float(zs[i_max[2]]), 3)]
            else:
                centro, alcance_x, pico = [0.0, 0.0, 0.0], 0.0, None

            def sonda_valor(p):
                g = [(p[0] + 1) / 2 * (NX - 1),
                     (p[1] + 1) / 2 * (NY - 1),
                     (p[2] + 1) / 2 * (NZ - 1)]
                lo = [int(min(max(math.floor(v), 0), n - 2))
                      for v, n in zip(g, (NX, NY, NZ))]
                fr = [min(max(g[k] - lo[k], 0.0), 1.0) for k in range(3)]
                val = 0.0
                for dx in (0, 1):
                    for dy in (0, 1):
                        for dz in (0, 1):
                            w = ((fr[0] if dx else 1 - fr[0])
                                 * (fr[1] if dy else 1 - fr[1])
                                 * (fr[2] if dz else 1 - fr[2]))
                            val += w * conc[lo[0] + dx, lo[1] + dy,
                                            lo[2] + dz]
                return round(float(val), 6)

            return self._respuesta3d(
                t0, segundos=seg, rejilla=[NX, NY, NZ],
                masa_total=round(masa, 4), centro_de_masa=centro,
                alcance_x=round(alcance_x, 3),
                concentracion_maxima=round(float(conc.max()), 4),
                punto_maximo=pico,
                sondas=[{'x': x, 'y': y, 'z': z,
                         'concentracion': sonda_valor((x, y, z))}
                        for x, y, z in sondas],
                nota='transporte semi-lagrangiano del prototipo sobre '
                     'campo estacionario, no validado contra solver; '
                     'concentracion en unidades del motor')

    def planificar_ruta_3d(self, inicio, objetivo):
        """Ruta de dron 3D con arrastre imaginando el campo 3D
        (MPPI H=8 K=48 adaptado del experimento 2D). Exito,
        colision, pasos, energia y distancia minima. Obstaculos
        moviles extrapolados c+V*t en el rollout (Galileo 3D);
        suelo y=-1 cuenta como colision."""
        t0 = time.perf_counter()
        ini = np.array(_punto3(inicio, 'inicio'))
        fin = np.array(_punto3(objetivo, 'objetivo'))
        with self._lock:
            self._exigir_escena3d()
            for nombre, p in (('inicio', ini), ('objetivo', fin)):
                if float(sdf_obstaculos3d(p, self.obs3d)[0]) < R_AG \
                        or p[1] < -1 + R_AG:
                    raise ValueError(f'{nombre} esta dentro de un '
                                     'obstaculo, pegado a el o al suelo')
            rng = np.random.default_rng(1)
            H, K = 8, 48
            plan = np.zeros((H, 3)); plan[:, 0] = VMAX * 0.7
            p, energia, dmin = ini.copy(), 0.0, 9.0
            tray = [p.copy()]
            exito = colision = False
            pasos = MAXP
            for paso in range(MAXP):
                ruido = rng.standard_normal((K, H, 3)) * 0.35
                seq = plan[None] + ruido
                seq[0] = plan
                n = np.linalg.norm(seq, axis=2, keepdims=True)
                seq = seq * np.minimum(1.0, VMAX / (n + 1e-12))
                cand = np.repeat(p[None, :], K, 0)
                coste = np.zeros(K)
                dmin_obj = np.full(K, 9.0)
                for h in range(H):
                    a = seq[:, h]
                    th = (paso + h) * DT
                    viento, _ = self._campo3d(np.clip(cand, -1, 1), th)
                    cand = cand + DT * (a + DRAG * viento[:, :3])
                    d = sdf_obstaculos3d(np.clip(cand, -1, 1),
                                         self.obs3d, th + DT)
                    d = np.minimum(d, cand[:, 1] + 1.0)   # suelo
                    dg = np.linalg.norm(cand - fin, axis=1)
                    dmin_obj = np.minimum(dmin_obj, dg)
                    coste += 0.01 * dg + 0.002 * np.sum(a ** 2, 1)
                    coste += 0.05 * (dg > 0.10)
                    coste += np.where(d < R_AG + 0.02,
                                      50.0 * (R_AG + 0.10 - d), 0.0)
                    coste += np.where(np.abs(cand) > 0.98, 5.0,
                                      0.0).sum(1)
                coste += dmin_obj + 0.3 * np.linalg.norm(cand - fin,
                                                         axis=1)
                w = np.exp(-(coste - coste.min()) / 0.05)
                w /= w.sum()
                plan = np.sum(w[:, None, None] * seq, 0)
                a = plan[0].copy()
                plan = np.vstack([plan[1:], plan[-1:]])
                na = np.linalg.norm(a)
                if na > VMAX:
                    a = a * VMAX / na
                energia += float(a @ a) * DT
                viento, _ = self._campo3d(np.clip(p, -1, 1), paso * DT)
                p = p + DT * (a + DRAG * viento[0, :3])
                tray.append(p.copy())
                d_act = min(float(sdf_obstaculos3d(
                    np.clip(p, -1, 1), self.obs3d,
                    (paso + 1) * DT)[0]), p[1] + 1.0)
                dmin = min(dmin, d_act)
                if d_act < R_AG or np.any(np.abs(p) > 0.99):
                    colision, pasos = True, paso + 1
                    break
                if np.linalg.norm(p - fin) < 0.08:
                    exito, pasos = True, paso + 1
                    break
            tray = np.array(tray)
            idx = np.linspace(0, len(tray) - 1,
                              min(len(tray), 40)).astype(int)
            return self._respuesta3d(
                t0, exito=exito, colision=colision, pasos=pasos,
                tiempo_s=round(pasos * DT, 2),
                energia=round(energia, 3),
                distancia_minima_obstaculo=round(dmin, 3),
                altura_maxima=round(float(tray[:, 1].max()), 3),
                ruta=[[round(float(v), 3) for v in tray[i]]
                      for i in idx],
                nota='ruta simulada en el campo 3D de HexaTitan; '
                     'validacion contra solver 3D en '
                     'RESULTADOS_PUENTE.md (fase 3)')

    # ---------- despachador para tool-calling ----------
    def ejecutar(self, nombre, argumentos):
        """Punto de entrada del LLM: nunca lanza, devuelve JSON."""
        metodos = {'fijar_escena': self.fijar_escena,
                   'consultar_campo': self.consultar_campo,
                   'simular_humo': self.simular_humo,
                   'planificar_ruta': self.planificar_ruta,
                   'evaluar_seguridad': self.evaluar_seguridad,
                   'comparar_escenarios': self.comparar_escenarios,
                   'optimizar': self.optimizar,
                   'zona_segura': self.zona_segura,
                   'fijar_escena_3d': self.fijar_escena_3d,
                   'consultar_campo_3d': self.consultar_campo_3d,
                   'simular_humo_3d': self.simular_humo_3d,
                   'planificar_ruta_3d': self.planificar_ruta_3d}
        if nombre not in metodos:
            return {'error': f'herramienta desconocida: {nombre!r}',
                    'herramientas': sorted(metodos)}
        if not isinstance(argumentos, dict):
            return {'error': 'argumentos debe ser un objeto JSON'}
        try:
            return metodos[nombre](**argumentos)
        except TypeError as e:
            return {'error': f'argumentos invalidos para {nombre}: {e}'}
        except (ValueError, RuntimeError) as e:
            return {'error': str(e)}


if __name__ == '__main__':
    with HexaTitanTool() as tool:
        print(json.dumps(tool.ejecutar('fijar_escena', {
            'obstaculos': [{'tipo': 'rectangulo', 'cx': 0.0, 'cy': 0.0,
                            'ax': 0.15, 'ay': 0.3, 'angulo': 0.2}],
            'reynolds': 200}), indent=1, ensure_ascii=False))
        print(json.dumps(tool.ejecutar('consultar_campo', {
            'puntos': [[-0.8, 0.0], [0.4, 0.0], [0.4, 0.5]]}),
            indent=1, ensure_ascii=False))
