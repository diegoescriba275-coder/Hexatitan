#!/usr/bin/env python3
"""Tests del puente HexaTitan <-> LLM. Autor de la idea: Didac."""
import json, os, sys, threading, unittest
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hexatitan_tool import HexaTitanTool

EDIFICIO = [{'tipo': 'rectangulo', 'cx': 0.0, 'cy': 0.0,
             'ax': 0.15, 'ay': 0.3, 'angulo': 0.0}]


class TestPuente(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tool = HexaTitanTool()

    @classmethod
    def tearDownClass(cls):
        cls.tool.cerrar()

    def setUp(self):
        r = self.tool.ejecutar('fijar_escena',
                               {'obstaculos': EDIFICIO, 'reynolds': 200})
        self.assertTrue(r['ok'])

    def test_campo_estela_y_entrada(self):
        r = self.tool.ejecutar('consultar_campo',
                               {'puntos': [[-0.8, 0.0], [0.4, 0.0],
                                           [0.0, 0.0]]})
        self.assertAlmostEqual(r['puntos'][0]['vx'], 1.0, delta=0.15)
        self.assertLess(r['puntos'][1]['vx'], 0.3)   # estela lenta
        self.assertTrue(r['puntos'][2]['dentro_de_obstaculo'])
        self.assertEqual(r['incertidumbre']['error_campo_rmse'], 0.099)
        json.dumps(r)  # serializable

    def test_humo(self):
        r = self.tool.ejecutar('simular_humo', {
            'emisores': [{'x': -0.6, 'y': 0.0}], 'segundos': 3.0,
            'puntos_sonda': [[0.8, 0.0]]})
        self.assertGreater(r['masa_total'], 0)
        self.assertGreater(r['alcance_x'], 0.0)
        self.assertGreater(r['centro_de_masa'][0], -0.6)

    def test_ruta_rapida_y_economica(self):
        for modo in ('rapido', 'economico'):
            r = self.tool.ejecutar('planificar_ruta', {
                'inicio': [-0.85, 0.0], 'objetivo': [0.85, 0.0],
                'modo': modo})
            self.assertTrue(r['exito'], (modo, r))
            self.assertFalse(r['colision'])
            self.assertGreater(r['distancia_minima_obstaculo'], 0.03)

    def test_seguridad(self):
        r = self.tool.ejecutar('evaluar_seguridad', {'punto': [0.0, 0.0]})
        self.assertIn('colision', r['veredicto'])
        r = self.tool.ejecutar('evaluar_seguridad', {'punto': [0.8, 0.8]})
        self.assertIn('seguro', r['veredicto'])

    def test_errores_entrada(self):
        casos = [
            ('fijar_escena', {'obstaculos': EDIFICIO, 'reynolds': 100000}),
            ('fijar_escena', {'obstaculos': [{'tipo': 'esfera', 'cx': 0,
                                              'cy': 0}]}),
            ('fijar_escena', {'obstaculos': [{'tipo': 'circulo', 'cx': 2,
                                              'cy': 0, 'radio': 0.2}]}),
            ('consultar_campo', {'puntos': [[5.0, 0.0]]}),
            ('consultar_campo', {'puntos': []}),
            ('simular_humo', {'emisores': [], 'segundos': 5}),
            ('simular_humo', {'emisores': [{'x': 0, 'y': 0}],
                              'segundos': 999}),
            ('planificar_ruta', {'inicio': [0, 0], 'objetivo': [0.8, 0]}),
            ('planificar_ruta', {'inicio': [-0.8, 0], 'objetivo': [0.8, 0],
                                 'modo': 'teletransporte'}),
            ('evaluar_seguridad', {}),
            ('herramienta_inventada', {}),
            ('consultar_campo', {'puntos': 'no-es-lista'}),
        ]
        for nombre, args in casos:
            r = self.tool.ejecutar(nombre, args)
            self.assertIn('error', r, (nombre, args, r))

    def test_sin_escena(self):
        with HexaTitanTool() as t:
            r = t.ejecutar('consultar_campo', {'puntos': [[0, 0]]})
            self.assertIn('error', r)

    def test_concurrencia(self):
        errores = []

        def trabajador(n):
            try:
                for _ in range(20):
                    r = self.tool.ejecutar(
                        'consultar_campo',
                        {'puntos': [[-0.8, 0.0], [0.4, 0.0]]})
                    assert 'puntos' in r, r
                    r = self.tool.ejecutar('evaluar_seguridad',
                                           {'punto': [0.8, 0.8]})
                    assert 'veredicto' in r, r
            except Exception as e:  # noqa
                errores.append(e)

        hilos = [threading.Thread(target=trabajador, args=(i,))
                 for i in range(8)]
        for h in hilos:
            h.start()
        for h in hilos:
            h.join()
        self.assertEqual(errores, [])

    def test_tools_json(self):
        ruta = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                            'tools.json')
        datos = json.load(open(ruta))
        nombres = {t['function']['name'] for t in datos['tools']}
        self.assertEqual(nombres, {'fijar_escena', 'consultar_campo',
                                   'simular_humo', 'planificar_ruta',
                                   'evaluar_seguridad',
                                   'comparar_escenarios', 'optimizar',
                                   'zona_segura', 'fijar_escena_3d',
                                   'consultar_campo_3d',
                                   'simular_humo_3d',
                                   'planificar_ruta_3d'})
        self.assertIn('prompt_sistema', datos)

    def test_comparar_escenarios(self):
        r = self.tool.ejecutar('comparar_escenarios', {
            'variantes': [
                {'nombre': 'girado',
                 'obstaculos': [dict(EDIFICIO[0], angulo=0.4)]},
                {'nombre': 'Re60', 'reynolds': 60}],
            'metrica': {'tipo': 'velocidad_punto', 'punto': [0.4, 0.0],
                        'componente': 'vx'}})
        self.assertNotIn('error', r, r)
        self.assertEqual(len(r['tabla']), 3)  # base + 2 variantes
        base = [f for f in r['tabla'] if f['nombre'] == 'base'][0]
        self.assertEqual(base['diferencia_frente_a_base'], 0.0)
        self.assertEqual(r['mejor'], r['tabla'][0]['nombre'])
        # escena base restaurada (angulo 0, Re 200)
        self.assertEqual(self.tool.obs[0]['angulo'], 0.0)
        self.assertEqual(self.tool.re, 200)

    def test_optimizar_angulo(self):
        r = self.tool.ejecutar('optimizar', {
            'parametro': {'tipo': 'angulo_obstaculo', 'indice': 0},
            'metrica': {'tipo': 'velocidad_punto', 'punto': [0.4, 0.0],
                        'componente': 'vx', 'sentido': 'maximizar'},
            'rango': [-0.7, 0.7], 'max_evaluaciones': 15})
        self.assertNotIn('error', r, r)
        self.assertLessEqual(r['evaluaciones'], 15)
        self.assertEqual(len(r['curva']), r['evaluaciones'])
        self.assertGreaterEqual(r['mejor_valor_metrica'],
                                max(c['valor_metrica']
                                    for c in r['curva']) - 1e-9)
        self.assertIn('no optimo global', r['nota'])

    def test_zona_segura(self):
        r = self.tool.ejecutar('zona_segura', {
            'emisores': [{'x': -0.6, 'y': 0.0}], 'segundos': 5.0,
            'umbral': 0.01, 'n_sondas': 9})
        self.assertNotIn('error', r, r)
        self.assertEqual(r['n_puntos'], 81)
        self.assertGreater(r['n_limpios'], 0)
        self.assertLess(r['n_limpios'], 81)  # algo de humo llega
        for p in r['mejores_puntos_seguros']:
            self.assertTrue(p['limpio_tras_T'])
        self.assertEqual(r['umbral_concentracion'], 0.01)
        json.dumps(r)  # serializable para MCP/tool-calling

    def test_errores_decision(self):
        casos = [
            ('comparar_escenarios', {'variantes': [],
                                     'metrica': {'tipo': 'velocidad_punto',
                                                 'punto': [0, 0]}}),
            ('comparar_escenarios', {'variantes': [{'nombre': 'x'}] * 9,
                                     'metrica': {'tipo': 'inventada'}}),
            ('optimizar', {'parametro': {'tipo': 'reynolds'},
                           'metrica': {'tipo': 'velocidad_punto',
                                       'punto': [0, 0]},
                           'rango': [50, 300]}),
            ('optimizar', {'parametro': {'tipo': 'angulo_obstaculo',
                                         'indice': 5},
                           'metrica': {'tipo': 'velocidad_punto',
                                       'punto': [0, 0]},
                           'rango': [-1, 1]}),
            ('optimizar', {'parametro': {'tipo': 'posicion_barrera_x'},
                           'metrica': {'tipo': 'velocidad_punto',
                                       'punto': [0, 0]},
                           'rango': [0.5, -0.5]}),
            ('zona_segura', {'emisores': [{'x': 0, 'y': 0}],
                             'umbral': 0}),
            ('zona_segura', {'emisores': [{'x': 0, 'y': 0}],
                             'n_sondas': 99}),
        ]
        for nombre, args in casos:
            r = self.tool.ejecutar(nombre, args)
            self.assertIn('error', r, (nombre, args, r))


EDIFICIO3D = [{'tipo': 'caja', 'cx': 0.0, 'cy': -0.55, 'cz': 0.0,
               'ax': 0.2, 'ay': 0.45, 'az': 0.25}]


class TestPuente3D(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tool = HexaTitanTool()

    @classmethod
    def tearDownClass(cls):
        cls.tool.cerrar()

    def setUp(self):
        r = self.tool.ejecutar('fijar_escena_3d',
                               {'obstaculos': EDIFICIO3D, 'reynolds': 150})
        self.assertTrue(r['ok'], r)

    def test_campo_tejado_estela_e_interior(self):
        r = self.tool.ejecutar('consultar_campo_3d', {'puntos': [
            [-0.8, 0.0, 0.0], [0.1, 0.05, 0.0], [0.5, -0.5, 0.0],
            [0.0, -0.55, 0.0]]})
        self.assertNotIn('error', r, r)
        self.assertAlmostEqual(r['puntos'][0]['vx'], 1.0, delta=0.2)
        self.assertGreater(r['puntos'][1]['vx'], 0.5)   # sobre tejado
        self.assertLess(r['puntos'][2]['vx'], 0.5)      # estela
        self.assertTrue(r['puntos'][3]['dentro_de_obstaculo'])
        self.assertEqual(r['puntos'][3]['vx'], 0.0)     # proyeccion
        self.assertIn('p_relativa', r['puntos'][0])
        self.assertEqual(r['incertidumbre']['error_campo_rmse_u'], 0.062)
        json.dumps(r)

    def test_capsula_y_multi_incertidumbre(self):
        r = self.tool.ejecutar('fijar_escena_3d', {'obstaculos': [
            {'tipo': 'capsula', 'cx': 0, 'cy': -0.55, 'cz': 0,
             'radio': 0.15, 'ay': 0.45, 'pitch': 0.5}], 'reynolds': 120})
        self.assertEqual(r['incertidumbre']['error_campo_rmse_u'], 0.051)
        r = self.tool.ejecutar('fijar_escena_3d', {'obstaculos': [
            dict(EDIFICIO3D[0], pitch=0.3)], 'reynolds': 120})
        self.assertEqual(r['incertidumbre']['error_campo_rmse_u'], 0.083)
        r = self.tool.ejecutar('fijar_escena_3d', {'obstaculos': [
            dict(EDIFICIO3D[0], cz=-0.35),
            dict(EDIFICIO3D[0], cx=0.3, cz=0.35)], 'reynolds': 120})
        self.assertEqual(r['incertidumbre']['error_campo_rmse_u'], 0.158)
        r = self.tool.ejecutar('consultar_campo_3d',
                               {'puntos': [[0.0, 0.0, 0.0]]})
        self.assertNotIn('error', r, r)
        json.dumps(r)

    def test_humo_3d(self):
        r = self.tool.ejecutar('simular_humo_3d', {
            'emisores': [{'x': -0.7, 'y': -0.2, 'z': 0.0, 'tasa': 2.0}],
            'segundos': 5.0, 'puntos_sonda': [[0.5, -0.2, 0.0]]})
        self.assertNotIn('error', r, r)
        self.assertGreater(r['masa_total'], 0)
        self.assertGreater(r['centro_de_masa'][0], -0.7)
        self.assertGreater(r['alcance_x'], 0.0)
        json.dumps(r)

    def test_ruta_3d_sobre_edificio(self):
        r = self.tool.ejecutar('planificar_ruta_3d', {
            'inicio': [-0.85, 0.0, 0.0], 'objetivo': [0.85, 0.0, 0.0]})
        self.assertNotIn('error', r, r)
        self.assertTrue(r['exito'], r)
        self.assertFalse(r['colision'])
        self.assertGreater(r['distancia_minima_obstaculo'], 0.03)
        self.assertEqual(len(r['ruta'][0]), 3)
        json.dumps(r)

    def test_errores_3d(self):
        casos = [
            ('fijar_escena_3d', {'obstaculos': EDIFICIO3D,
                                 'reynolds': 100000}),
            ('fijar_escena_3d', {'obstaculos': EDIFICIO3D,
                                 'reynolds': 10}),
            ('fijar_escena_3d', {'obstaculos': [
                dict(EDIFICIO3D[0], vx=2.0)]}),
            ('fijar_escena_3d', {'obstaculos': [
                dict(EDIFICIO3D[0], pitch=1.2)]}),
            ('fijar_escena_3d', {'obstaculos': [
                {'tipo': 'cilindro', 'cx': 0, 'cy': 0, 'cz': 0}]}),
            ('fijar_escena_3d', {'obstaculos': [
                dict(EDIFICIO3D[0], cy=-0.9)]}),   # penetra suelo
            ('consultar_campo_3d', {'puntos': [[0.0, 0.0]]}),
            ('consultar_campo_3d', {'puntos': [[2.0, 0.0, 0.0]]}),
            ('simular_humo_3d', {'emisores': [], 'segundos': 5}),
            ('planificar_ruta_3d', {'inicio': [0, -0.55, 0],
                                    'objetivo': [0.85, 0, 0]}),
        ]
        for nombre, args in casos:
            r = self.tool.ejecutar(nombre, args)
            self.assertIn('error', r, (nombre, args, r))

    def test_galileo_3d_movil(self):
        r = self.tool.ejecutar('fijar_escena_3d', {'obstaculos': [
            {'tipo': 'capsula', 'cx': 0, 'cy': -0.2, 'cz': 0,
             'radio': 0.16, 'ay': 0.42, 'vz': 0.5}],
            'reynolds': 120})
        self.assertTrue(r['ok'], r)
        self.assertIn('Galileo', r['incertidumbre']['clase'])
        r = self.tool.ejecutar('consultar_campo_3d', {'puntos': [
            [0.0, -0.2, 0.0], [0.5, -0.2, -0.35],
            [0.5, -0.2, 0.35]]})
        self.assertEqual(r['puntos'][0]['vz'], 0.5)  # interior
        # estela desplazada contra el movimiento (+z -> estela -z)
        self.assertLess(r['puntos'][1]['vx'], r['puntos'][2]['vx'])
        self.assertGreater(r['puntos'][1]['vz'], 0.2)
        json.dumps(r)
        r = self.tool.ejecutar('planificar_ruta_3d', {
            'inicio': [-0.85, -0.2, -0.4],
            'objetivo': [0.85, -0.2, 0.3]})
        self.assertNotIn('error', r, r)
        json.dumps(r)

    def test_sin_escena_3d(self):
        with HexaTitanTool() as t:
            r = t.ejecutar('consultar_campo_3d',
                           {'puntos': [[0, 0, 0]]})
            self.assertIn('error', r)


if __name__ == '__main__':
    unittest.main(verbosity=2)
