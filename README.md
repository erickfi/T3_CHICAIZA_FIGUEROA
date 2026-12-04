# TALLER 3 - Concurrencia: mutex, semáforos y colas

**Proyecto:** T3_CHICAIZA_FIGUEROA

**Asignatura:** Sistemas Empotrados y de Tiempo Real

**Curso:** 2026-27

## 1. Integrantes y roles

- Chicaiza Freddy - Programación y montaje.
- Figueroa Erick - Programación y documentación.

## 2. Asignación de pines

La asignación de pines se centraliza en el archivo
[`main/pines.h`](main/pines.h).

| Elemento | GPIO | Observaciones |
|---|---|---|
| LED externo | GPIO4 | Salida PWM mediante LEDC, activa a nivel alto. |
| Pulsador | GPIO5 | Entrada con resistencia pull-up externa, activa a nivel bajo. |
| BME280 SDA | GPIO8 | Línea de datos I2C. |
| BME280 SCL | GPIO9 | Línea de reloj I2C. |
| BME280 | Dirección 0x77 | Comunicación I2C a 100 kHz. |

### Montaje

El LED se conecta al GPIO4 mediante una resistencia en serie y a GND.
El pulsador utiliza una resistencia pull-up externa conectada a 3V3,
con GPIO5 en el nodo de entrada y el contacto opuesto conectado a GND.
El BME280 se alimenta a 3,3 V y comparte la masa del circuito.

## 3. Compilación y grabación

El proyecto se desarrolla utilizando Visual Studio Code, ESP-IDF
y una placa ESP32-S3.

Desde una terminal de ESP-IDF:

```bash
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

Se debe sustituir `COMx` por el puerto correspondiente a la placa.

La configuración del proyecto se recoge en
[`sdkconfig.defaults`](sdkconfig.defaults).

Se utiliza una frecuencia de tick de 1000 Hz, UART0 a 115200 baudios,
las funciones de diagnóstico de tareas habilitadas y un plazo del
Task Watchdog de 60 segundos.

## 4. Integración y tabla de tareas

Se mantienen los componentes del Taller 2 y se incorporan
`registro`, `aviso`, `inversion` y `guardiana`.

El archivo `main.c` se encarga de inicializar los componentes.
Los mecanismos de sincronización se crean antes de arrancar las
tareas y habilitar las interrupciones que los utilizan.

### Tabla de tareas propias

Los tamaños de pila y las marcas de agua se expresan en bytes.

| Tarea | Prioridad | Afinidad | Periodo o activación | Pila asignada (B) | Pila mínima libre (B) | Justificación de prioridad |
|---|---:|---|---|---:|---:|---|
| `carga1` | 2/3 | CPU0 | 20 ms de cálculo y 27 ms de espera; cálculo continuo en inanición | 3072 | 2380 | Permite estudiar turnos e inanición. |
| `carga2` | 2 | CPU0 | 20 ms de cálculo y 27 ms de espera | 3072 | 2372 | Compite con carga1. |
| `informe` | 4 | CPU1 | 1000 ms | 3072 | 2320 | Evita interferir en las prioridades de P2. |
| `periodica` | 3 | CPU0 | 1000 ms | 4096 | 2820 | Favorece la adquisición frente a la carga de prioridad 2. |
| `aviso` | 4 | CPU1 | 97 ms | 4096 | 3212 | Lectura breve del registro sin competir directamente con P2. |
| `tarea_ledc` | 5 | Libre | Orden recibida por cola | 4096 | 2632 | Atención de las órdenes del actuador. |
| `tarea_consola` | 4 | Libre | Recepción UART | 4096 | 2376 | Permite atender comandos durante la inanición. |
| `tarea_pulsador` | 10 | CPU0 | Aviso mediante semáforo | 3072 | 2336 | Reduce la latencia de respuesta a la ISR. |
| `p2_baja` | 1 | CPU1 | Notificación | 3072 | 2356 | Posee inicialmente el recurso experimental. |
| `p2_media` | 2 | CPU1 | Notificación | 3072 | 2396 | Puede interrumpir a la tarea baja. |
| `p2_alta` | 3 | CPU1 | Notificación | 3072 | 2356 | Solicita el recurso ocupado por la baja. |
| `guardiana` | 4 | CPU1 | Recepción por cola | 4096 | 2616 | Procesa sucesos incluso durante la inanición de CPU0. |
| `p4_medida` | 4 | CPU1 | Eventos de temporizadores | 4096 | 3020 | Procesa las medidas temporales del Taller 2. |

Las marcas de agua proceden de las pruebas complementarias, excepto
las correspondientes a las tres tareas de P2, que se obtienen de
la primera integración, después de ejecutar sus ensayos.

### Interpretación del listado de tareas

La consulta mediante el comando `tareas` confirma que las tres
tareas de P2 están fijadas a CPU1, la tarea del pulsador a CPU0
y la guardiana a CPU1.

Las tareas periódicas y las consumidoras de eventos permanecen
habitualmente bloqueadas (`B`). Las tareas de P2 aparecen como
suspendidas (`S`) mientras esperan sus notificaciones indefinidamente.
La consola aparece en ejecución (`X`) al realizar la consulta.

Las tareas inactivas aparecen preparadas (`R`). Las tareas del
sistema también figuran en los registros de resultados.

Todas las tareas propias presentan margen de pila en las condiciones
ensayadas. La menor marca de agua recogida es de 2320 bytes,
correspondiente a `informe`.

### Reparto del procesador

| Tarea | Uso acumulado de CPU |
|---|---:|
| IDLE0 | 79 % |
| IDLE1 | 99 % |
| carga1 | 13 % |
| carga2 | 6 % |
| Resto de tareas propias | Inferior al 1 % individualmente |

La ocupación aproximada de CPU0 es del 21 % y la de CPU1 del 1 %.

CPU0 presenta una ocupación mayor debido a las tareas de carga.
Estos porcentajes son acumulativos desde el arranque e incluyen
los diferentes ensayos realizados.

**Evidencias:**

- [Comprobación inicial](resultados/00_Comprobacion_inicial.txt).
- [Primera integración](resultados/05_Integracion_final.txt).
- [Integración complementaria](resultados/06_Pruebas_complementarias.txt).

## 5. Recursos y mecanismos de comunicación

| Recurso o mensaje | Escritor o productor | Lector o consumidor | Mecanismo | Plazo y justificación |
|---|---|---|---|---|
| Última medida BME280 | Tarea periódica | Aviso y consola | Mutex | 10 ms. Garantiza la coherencia del registro. |
| Campos individuales e identificadores del registro | Tarea periódica | Aviso y consola | Spinlock | Secciones críticas breves, incluso durante el ensayo sin mutex. |
| Configuración y estadísticas de P1 | Consola y funciones de acceso | Consola y funciones de acceso | Spinlock | Protege las cuentas y los cambios de configuración. |
| Número de escritura del registro | Tarea periódica | Función de escritura | Un solo escritor | Identifica los campos pertenecientes a una misma medida. |
| Número de adquisición | Tarea periódica | Guardiana mediante mensaje | Un solo escritor | Identifica cada intento de adquisición. |
| Dispositivo I2C | Tarea periódica | Tarea periódica | Un solo propietario | Transacciones I2C con plazo de 100 ms. |
| Estado del umbral de temperatura | Aviso | Aviso | Un solo escritor | Permite detectar los cruces sin repetir avisos. |
| Recurso experimental P2 | Baja y alta | Baja y alta | Semáforo binario o mutex | Suma de los trabajos de baja y media más 250 ms. |
| Parámetros y secuencia de P2 | Consola y tarea baja | Tareas de P2 | Notificaciones directas | Espera indefinida del aviso. |
| Resultados de P2 | Tres tareas de P2 | Consola | Semáforo contador | Espera de tres avisos de finalización. |
| Calibración del cálculo P2 | Baja | Tareas de P2 | Un solo escritor y orden de avisos | Se calcula antes del trabajo experimental. |
| Aviso del pulsador | ISR GPIO | Tarea del pulsador | Semáforo binario | ISR sin espera; tarea con espera indefinida. |
| Instante del flanco pendiente | ISR GPIO | Tarea del pulsador | Spinlock y semáforo | Evita sobrescribir un aviso pendiente. |
| Contador de flancos | ISR y consola al reiniciarlo | Consola | Spinlock | Lectura y puesta a cero indivisibles. |
| Flancos sin aviso adicional | ISR GPIO | Consola | Spinlock | Protege el contador compartido. |
| Pulsaciones válidas | Tarea del pulsador | Consola | Spinlock | Consulta segura del contador. |
| Estadísticas de latencia | Tarea del pulsador y consola al reiniciar | Consola | Spinlock | Copia coherente de mínimo, máximo, suma y muestras. |
| Número de flanco P4 | ISR GPIO | Guardiana mediante mensaje | Un solo escritor | Independiente del contador reiniciable de P3. |
| Sucesos de sensor y pulsador | Tarea periódica e ISR GPIO | Guardiana | Cola de 32 mensajes | Envío sin espera; recepción indefinida. |
| Estadísticas de la guardiana | Productores y guardiana | Consola | Spinlock | Protege las cuentas compartidas. |
| Órdenes del LED | Consola y pulsador | Tarea LEDC | Cola de 12 mensajes | Envío sin espera; recepción indefinida. |
| Salida PWM | Tarea LEDC | Periférico LEDC | Un solo propietario | Evita escrituras concurrentes sobre la salida. |
| Estado y duty del LED | Tarea LEDC | Consola | Mutex | Espera indefinida; acceso breve. |
| Modo y generación de carga | Consola | Tareas y callbacks | Operaciones atómicas y spinlock | Consulta segura del modo de carga. |
| Contadores de carga | Cada tarea de carga | Informe y consultas de estado | Operaciones atómicas | Un solo escritor por contador. |
| Resúmenes de adquisición periódica | Tarea periódica | Consola | Spinlock | Copia coherente del resumen. |
| Eventos de temporizadores T2 | Callbacks ESP Timer y FreeRTOS | p4_medida | Cola de 64 mensajes | Envío sin espera; recepción indefinida. |
| Configuración de temporizadores T2 | Consola | Callbacks y consola | Mutex y operaciones atómicas | Mutex con espera indefinida; callbacks sin espera por él. |
| Época y periodo de temporizadores | Función de reconfiguración | Callbacks y tarea de medida | Operaciones atómicas | Permite detectar cambios de configuración. |
| Secuencias y pérdidas de temporizadores | Callbacks | Tarea de medida y consola | Operaciones atómicas | Contabilización sin bloquear los callbacks. |
| Resúmenes de temporizadores | p4_medida | Consola | Spinlock | Copia coherente de estadísticas. |
| Acumuladores de ventanas estadísticas | Tarea periódica o p4_medida | Su propia tarea | Un solo escritor | No se comparten directamente. |

### Dimensionamiento de las colas

| Cola | Mensaje | Longitud | Política de cola llena |
|---|---|---:|---|
| LED | Tipo de orden, modo y porcentaje de duty | 12 | Descartar la orden y devolver un error. |
| Temporizadores T2 | Instante, época, secuencia, periodo, generación, modo y origen | 64 | Descartar y contabilizar la pérdida por origen. |
| Guardiana T3 | Instante, tipo de suceso, número y código de error | 32 | Descartar y contabilizar el fallo por origen. |

La cola del LED conserva las 12 posiciones del Taller 2.
Como escenario de dimensionamiento, permite almacenar seis órdenes
de cada productor sin consumo intermedio. No se ha medido su
ocupación máxima.

La cola de temporizadores recibe nominalmente 200 mensajes por
segundo con ambos temporizadores configurados a 10 ms.

$$
\frac{64}{200}=0.32\ s
$$

Su capacidad permite absorber aproximadamente 320 ms de producción
nominal sin consumo, partiendo de una cola vacía. Con un periodo de
5 ms este margen se reduce a 160 ms.

El dimensionamiento de la cola de la guardiana se justifica en P4.

### Orden de los cerrojos

No se toman simultáneamente dos mutex propios del proyecto.

En P1 se toma primero el mutex del registro y después el spinlock
durante la copia de cada campo. El spinlock se libera antes de
realizar cualquier espera artificial y antes de devolver el mutex.

No existe un camino inverso que mantenga el spinlock mientras
espera por el mutex, evitando una espera circular entre ambos.

Las trazas de las cuatro prácticas se realizan fuera de sus
cerrojos propios.

Como excepción heredada del Taller 2, existe una ruta de error
en la reconfiguración de temporizadores que puede escribir una
traza mientras mantiene su mutex de control. Esta ruta queda
identificada como aspecto pendiente de mejora.

## 6. P1 - Recurso compartido con mutex

### Implementación

Se crea el componente [`registro`](components/registro/registro.c)
para almacenar temperatura, presión, humedad e instante de
adquisición.

La tarea periódica escribe mediante `registro_escribir()`.
La consola y la nueva tarea de aviso leen mediante
`registro_leer()`.

Cada campo almacena también el número de la medida que lo escribió.
Si los números no coinciden, la lectura se considera mezclada,
se contabiliza y se descarta.

El modo experimental permite desactivar el mutex e introducir
retardos entre la escritura de los cuatro campos. Cada operación
conserva una copia de la configuración utilizada hasta finalizar.

Se utilizan spinlocks breves para proteger los campos individuales
y las estadísticas, sin mantenerlos durante los retardos.

### Justificación del mutex y su plazo

Se utiliza un mutex porque el registro compuesto debe conservar
su coherencia entre tareas de distintos núcleos. El plazo de 10 ms
es superior a la duración normal observada de escritura y pequeño
respecto a los periodos de adquisición y lectura.

Si vence el plazo, el escritor descarta la publicación y los
lectores reintentan en su siguiente activación o informan del error.

### Tarea de aviso

La tarea `aviso` lee el registro cada 97 ms y detecta cruces
ascendentes y descendentes del umbral de 25 °C.

Los periodos de escritura y lectura son coprimos:

$$
\operatorname{mcd}(1000,97)=1
$$

Esto permite variar la fase relativa entre ambas tareas y detectar
lecturas mezcladas durante el ensayo sin mutex.

### Resultados experimentales

| Parámetro | Normal | Sin mutex | Mutex con espera |
|---|---:|---:|---:|
| Mutex | ON | OFF | ON |
| Espera entre campos (ms) | 0 | 20 | 20 |
| Escrituras completas | 63 | 53 | 59 |
| Lecturas totales | 651 | 546 | 611 |
| Lecturas coherentes | 651 | 513 | 582 |
| Lecturas mezcladas | 0 | 33 | 0 |
| Lecturas vacías | 0 | 0 | 0 |
| Plazos vencidos de lectura | 0 | 0 | 29 |
| Plazos vencidos de escritura | 0 | 0 | 0 |
| Duración máxima de escritura (µs) | 17 | 59462 | 59453 |

Los ensayos tuvieron duraciones aproximadas de 63, 53 y 59 segundos.
La duración se controló manualmente.

### Análisis de resultados

**Funcionamiento normal.**

La escritura dura como máximo 17 µs en el ensayo, un valor
muy inferior al plazo de 10000 µs. No aparecen lecturas mezcladas
ni plazos vencidos.

**Funcionamiento sin mutex.**

La escritura presenta tres esperas de 20 ms, con una duración
máxima observada de 59.462 ms.

La estimación del número de lecturas mezcladas es:

$$
N_{mezcladas}\approx546\cdot\frac{59.462}{1000}
=32.47
$$

Experimentalmente se obtienen 33 lecturas mezcladas, resultado
próximo al esperado.

**Funcionamiento con mutex y espera artificial.**

El lector puede agotar su plazo cuando la escritura permanece
ocupada durante más de 10 ms desde su petición.

$$
N_{vencidos}\approx611\cdot\frac{59.453-10}{1000}
=30.22
$$

Experimentalmente se obtienen 29 plazos vencidos de lectura
y ninguna lectura mezclada.

No vencen plazos de escritura porque los lectores mantienen
el recurso durante intervalos breves.

Las estimaciones utilizan las duraciones máximas observadas
como aproximación y dependen de las fases relativas de las tareas.

### Aviso por temperatura

Se registran cruces en ambos sentidos:

```text
AVISO: Cruce ascendente: T=25.91 C; umbral=25.00 C
AVISO: Cruce descendente: T=25.00 C; umbral=25.00 C
AVISO: Cruce ascendente: T=26.23 C; umbral=25.00 C
```

La temperatura mostrada en el cruce descendente está redondeada
a dos decimales.

### Incidencias y correcciones

En el primer ensayo sin mutex no se reiniciaron correctamente
las estadísticas porque existía una operación activa.

Se repitió el ensayo confirmando previamente la puesta a cero.
Los resultados independientes se utilizan en la tabla definitiva.

**Evidencias:**

- [Resultados iniciales P1](resultados/01_P1_Mutex.txt).
- [Resultados complementarios P1](resultados/06_Pruebas_complementarias.txt).

## 7. P2 - Inversión de prioridad

### Implementación

Se crea el componente
[`inversion`](components/inversion/inversion.c).

Se utilizan tres tareas fijadas a CPU1:

- Baja: prioridad 1.
- Media: prioridad 2.
- Alta: prioridad 3.

La tarea baja toma el recurso y avisa a la alta. Cuando la
alta se bloquea, la baja consulta su prioridad efectiva y
avisa a la media.

La baja y la alta comparten un recurso protegido mediante
el cerrojo seleccionado. La media realiza un cálculo sin
utilizar dicho recurso.

Las tareas se coordinan mediante notificaciones directas
y comunican su finalización mediante un semáforo contador.
La consola muestra el resultado cuando las tres han terminado.

El trabajo se realiza mediante un número fijo de iteraciones
calibradas previamente, no mediante esperas bloqueantes.

### Justificación del núcleo y las prioridades

Se selecciona CPU1 para evitar la interferencia directa de las
tareas de carga y del servicio de temporizadores de CPU0.

Las prioridades 1, 2 y 3 permiten reproducir la inversión de
prioridad. Se aumenta la prioridad de `informe` de 2 a 4 para
que ninguna otra tarea de CPU1 compita en ese intervalo.

### Parámetros experimentales

El trabajo de la tarea baja se fija en 50 ms y el cálculo de
la media se configura en 100 o 200 ms.

El plazo del cerrojo se obtiene mediante:

$$
T_{plazo}=T_{baja}+T_{media}+250\ ms
$$

Los plazos utilizados son de 400 y 500 ms, respectivamente.

### Resultados experimentales

| Cerrojo | Baja (ms) | Media (ms) | Espera alta (ms) | Retención baja (ms) | Prioridad durante | Prioridad después |
|---|---:|---:|---:|---:|---:|---:|
| Semáforo | 50 | 100 | 150.192 | 150.162 | 1 | 1 |
| Semáforo | 50 | 100 | 150.170 | 150.170 | 1 | 1 |
| Semáforo | 50 | 100 | 150.214 | 150.218 | 1 | 1 |
| Mutex | 50 | 100 | 50.156 | 50.145 | 3 | 1 |
| Mutex | 50 | 100 | 50.116 | 50.107 | 3 | 1 |
| Mutex | 50 | 100 | 50.130 | 50.117 | 3 | 1 |
| Semáforo | 50 | 200 | 250.214 | 250.214 | 1 | 1 |
| Mutex | 50 | 200 | 50.134 | 50.125 | 3 | 1 |

La tarea media presenta los siguientes instantes de inicio
y finalización, relativos a la petición del cerrojo por la alta.

| Ensayo | Inicio media (ms) | Final media (ms) |
|---|---:|---:|
| Semáforo 1 | 0.043 | 100.091 |
| Semáforo 2 | 0.041 | 100.129 |
| Semáforo 3 | 0.043 | 100.142 |
| Mutex 1 | 50.190 | 150.322 |
| Mutex 2 | 50.168 | 150.219 |
| Mutex 3 | 50.175 | 150.279 |
| Semáforo 200 ms | 0.049 | 200.170 |
| Mutex 200 ms | 50.169 | 250.351 |

En todas las ejecuciones, la tarea alta obtiene el recurso
sin agotar su plazo y el valor final del recurso es 2.

### Análisis de resultados

Con el semáforo binario no existe herencia de prioridad.
La tarea media interrumpe a la baja mientras la alta
permanece bloqueada.

$$
T_{alta}\approx T_{baja}+T_{media}
$$

Con el mutex, la baja hereda temporalmente la prioridad 3
de la alta, impidiendo que la media interrumpa su trabajo.

$$
T_{alta}\approx T_{baja}
$$

| Cerrojo | Media (ms) | Espera teórica (ms) | Espera medida (ms) |
|---|---:|---:|---:|
| Semáforo | 100 | 150 | 150.192 |
| Mutex | 100 | 50 | 50.134 |
| Semáforo | 200 | 250 | 250.214 |
| Mutex | 200 | 50 | 50.134 |

Para los ensayos de 100 ms se utiliza la media de las tres
ejecuciones correspondientes.

Al duplicar el trabajo de la media, la espera de la alta
aumenta aproximadamente 100 ms con el semáforo y permanece
prácticamente constante con el mutex.

Se confirma experimentalmente la herencia de prioridad
y la recuperación de la prioridad original de la baja.

No fue necesario repetir los ensayos de P2.

**Evidencias:**

- [Resultados P2](resultados/02_P2_Inversion.txt).

## 8. P3 - De la rutina de interrupción a la tarea

### Implementación

Se modifica el componente
[`pulsador`](components/pulsador/pulsador.c), sustituyendo
la cola del Taller 2 por un semáforo binario.

La ISR captura el instante del flanco y avisa a la tarea
mediante `xSemaphoreGiveFromISR()`.

Al finalizar solicita el cambio de tarea mediante
`portYIELD_FROM_ISR()` cuando corresponde.

El instante de un aviso pendiente no se sobrescribe si
llega otro flanco antes de que se procese.

La tarea se fija en CPU0, donde se configura la interrupción,
y conserva prioridad 10 para poder interrumpir a las tareas
de carga.

El antirrebote de 20 ms se realiza fuera de la ISR.

### Medida de latencia

La latencia se calcula mediante la diferencia entre el instante
capturado en la ISR y el obtenido por la tarea después de tomar
el semáforo y copiar el instante del flanco.

$$
L=t_{tarea}-t_{ISR}
$$

Se utiliza una resta modular de 32 bits sin signo, válida
para intervalos inferiores a aproximadamente 71.58 minutos.

Los avisos que ya están pendientes cuando la tarea intenta
tomar el semáforo se contabilizan aparte.

La medida no incluye el tiempo entre el flanco eléctrico
y la entrada en la ISR, ni el antirrebote posterior.

### Justificación de la protección del contador

El contador de flancos se comparte entre la ISR y la consola.
Se utiliza un spinlock común mediante las variantes de entrada
y salida de sección crítica correspondientes a cada contexto.

Esto evita que un incremento de la ISR se pierda mientras
la consola lee y pone a cero el contador, incluso si ambos
accesos se producen desde núcleos distintos.

### Resultados experimentales

Se realizan diez pulsaciones completas sin carga y otras
diez con la carga en inanición.

| Magnitud | Sin carga | Inanición |
|---|---:|---:|
| Pulsaciones válidas | 10 | 10 |
| Flancos detectados | 23 | 20 |
| Muestras válidas | 20 | 20 |
| Avisos pendientes descartados | 2 | 0 |
| Latencia mínima (µs) | 39 | 36 |
| Latencia media (µs) | 51.200 | 47.350 |
| Latencia máxima (µs) | 66 | 59 |
| Periodo del tick (µs) | 1000 | 1000 |

La latencia máxima representa, respectivamente:

$$
\frac{66}{1000}\cdot100=6.6\%
$$

$$
\frac{59}{1000}\cdot100=5.9\%
$$

La latencia observada es muy inferior al periodo del tick.
La petición de cambio de contexto permite ejecutar la tarea
despertada sin esperar necesariamente al siguiente tick.

No se observa una degradación significativa de la latencia
durante la inanición, debido a la mayor prioridad de la
tarea del pulsador.

### Comprobación del contador

```text
T3> p3 flancos
P3: flancos detectados=20

T3> p3 flancos cero
P3: flancos antes del reinicio=20
P3: contador de flancos puesto a cero

T3> p3 flancos
P3: flancos detectados=0
```

Después de una pulsación adicional se registran dos flancos
y el contador acumulado de pulsaciones aumenta de 20 a 21.

### Incidencias y correcciones

Durante las primeras pruebas no se registraban correctamente
las pulsaciones debido a un error en el conexionado del botón.

GND estaba conectado al pin 2 del pulsador de cuatro terminales,
en lugar del pin 3 o 4, correspondiente a la otra pareja
de contactos.

Se corrigió esta conexión y se configuró el nivel activo
del pulsador a 0, de acuerdo con su resistencia pull-up externa.

Esta fue la única modificación realizada en el hardware.

También se amplió el plazo del Task Watchdog de 5 a 60 segundos,
manteniendo activa la supervisión de ambos núcleos, para evitar
interrupciones durante los ensayos de inanición.

Las pruebas complementarias confirmaron el funcionamiento
correcto del pulsador y no registraron avisos del watchdog.

**Evidencias:**

- [Primeras pruebas P3](resultados/03_P3_Latencia.txt).
- [Resultados definitivos P3](resultados/06_Pruebas_complementarias.txt).

## 9. P4 - Colas

### Implementación

Se crea el componente
[`guardiana`](components/guardiana/guardiana.c).

La guardiana es la única tarea encargada de escribir los
sucesos de adquisición del sensor y los flancos de la ISR.

El mensaje contiene el instante del suceso, su tipo, un número
de identificación y un código de error.

La cola se crea antes de arrancar la guardiana y sus productores.

El sensor utiliza `xQueueSend()` y la ISR utiliza
`xQueueSendFromISR()`.

La ISR comparte una única variable `despertada` entre la
entrega del semáforo de P3 y el envío a la cola de P4.
La variable se inicializa una sola vez y se solicita el
cambio de tarea al finalizar la ISR.

La guardiana espera mensajes mediante `xQueueReceive()`
con `portMAX_DELAY`.

### Justificación de la política de cola llena

Los dos productores envían sin espera y descartan el mensaje
entrante si no existe espacio disponible.

La ISR no puede bloquearse y el sensor debe mantener su periodo
de adquisición. Los fallos se contabilizan por separado para
cada productor.

### Justificación de la longitud de la cola

Se utiliza una cola de 32 mensajes.

El sensor genera nominalmente un mensaje por segundo.
Durante el ensayo normal, diez pulsaciones producen 24 flancos.

A 115200 baudios y formato 8N1, una línea de 60 caracteres
requiere aproximadamente:

$$
T=\frac{60\cdot10}{115200}=5.21\ ms
$$

La salida puede procesar nominalmente unas 192 líneas por segundo.

Como hipótesis conservadora de dimensionamiento, una acumulación
de 24 flancos y dos mensajes del sensor requeriría 26 posiciones.
La cola de 32 proporciona seis posiciones adicionales para
ese escenario.

Esta hipótesis no representa un límite garantizado de rebotes.
La suficiencia de la longitud se comprueba experimentalmente.

### Justificación de la prioridad y el núcleo

La guardiana se fija en CPU1 para mantener la escritura de
sucesos durante la inanición de CPU0.

Su prioridad 4 evita que las tres tareas de P2, de prioridades
1 a 3, retrasen directamente la atención de los mensajes.

### Medida de ocupación

La ocupación se estima inmediatamente después de recibir un
mensaje mediante `uxQueueMessagesWaiting() + 1`, limitando
el resultado a la longitud de la cola.

Se utiliza el procedimiento indicado en el guion. Los envíos
concurrentes pueden modificar la ocupación entre ambas llamadas.

### Resultados en funcionamiento normal

Durante aproximadamente 59 segundos se realizan diez pulsaciones.

| Magnitud | Inicial | Final | Incremento |
|---|---:|---:|---:|
| Envíos sensor | 436 | 495 | 59 |
| Envíos ISR | 45 | 69 | 24 |
| Fallidos sensor | 0 | 0 | 0 |
| Fallidos ISR | 0 | 0 | 0 |
| Mensajes recibidos | 481 | 564 | 83 |
| Ocupación actual | 0 | 0 | 0 |

El balance de mensajes es correcto:

$$
59+24-0=83
$$

### Resultados con inanición

Durante este ensayo se realizan cinco pulsaciones completas.

| Magnitud | Inicial | Final | Incremento |
|---|---:|---:|---:|
| Envíos sensor | 513 | 533 | 20 |
| Envíos ISR | 69 | 79 | 10 |
| Fallidos sensor | 0 | 0 | 0 |
| Fallidos ISR | 0 | 0 | 0 |
| Mensajes recibidos | 582 | 612 | 30 |

El incremento corresponde al intervalo completo entre las
consultas, incluidos los cambios de modo de carga.

$$
20+10-0=30
$$

Se confirma que la guardiana continúa funcionando durante
la inanición.

### Resultados finales acumulados

| Magnitud | Resultado |
|---|---:|
| Envíos sensor | 646 |
| Envíos ISR | 79 |
| Fallidos sensor | 0 |
| Fallidos ISR | 0 |
| Mensajes recibidos | 725 |
| Ocupación actual | 0 |
| Longitud de cola | 32 |
| Ocupación máxima observada | 2 |

Se cumple el balance:

$$
646+79=725
$$

La utilización máxima observada es:

$$
U_{max}=\frac{2}{32}\cdot100=6.25\%
$$

La cola presenta margen suficiente para las condiciones ensayadas.
No se registraron pérdidas de mensajes.

### Incidencias y correcciones

Durante las primeras pruebas, el sensor comenzó a generar
errores persistentes de adquisición:

```text
GUARDIANA: ERROR_LECTURA ... error=ESP_ERR_INVALID_RESPONSE
```

La guardiana comunicaba correctamente el fallo devuelto por
el controlador del sensor.

Se desconectó y volvió a conectar la placa, recuperando
el funcionamiento del BME280 sin modificar su conexionado
ni su controlador.

En las pruebas complementarias se registraron 538 mensajes
de medidas correctas y 79 mensajes de flancos, sin errores
de adquisición o publicación.

El fallo del sensor no volvió a reproducirse, aunque no se
pudo determinar su causa original.

La corrección del conexionado del pulsador permitió completar
las pruebas con ambos productores operativos.

**Evidencias:**

- [Primeras pruebas P4](resultados/04_P4_Colas.txt).
- [Resultados definitivos P4](resultados/06_Pruebas_complementarias.txt).

## 10. Comprobación de las funcionalidades heredadas

Durante la integración se verifica que las funcionalidades
del Taller 2 permanecen operativas.

La última ventana completa de adquisición del sensor en
modo parada presenta los siguientes resultados:

| Magnitud | Resultado |
|---|---:|
| Activaciones | 50 |
| Intervalos | 49 |
| Periodo medio (ms) | 1000.000 |
| Periodo mínimo (ms) | 999.998 |
| Periodo máximo (ms) | 1000.002 |
| Jitter (ms) | 0.004 |
| Rebases | 0 |
| Errores sensor | 0 |

Los temporizadores conservan un periodo nominal de 10 ms.

| Magnitud en parada | ESP Timer | FreeRTOS |
|---|---:|---:|
| Periodo medio (ms) | 10.000 | 10.000 |
| Jitter (ms) | 0.068 | 0.074 |
| Rebases | 0 | 0 |
| Envíos perdidos acumulados | 0 | 0 |

En modo corregido se observan 21 rebases y un jitter de
26.031 ms en el temporizador software de FreeRTOS.

Este comportamiento es compatible con los retrasos de su
tarea de servicio, de prioridad 1, frente a las tareas de
carga de mayor prioridad.

El resultado queda documentado como una limitación de la
temporización heredada.

El contador final del pulsador registra las 36 pulsaciones
válidas realizadas durante las pruebas complementarias.

**Evidencia:**

- [Integración complementaria](resultados/06_Pruebas_complementarias.txt).

## 11. Comandos de consola

| Comando | Función |
|---|---|
| `ayuda` | Lista los comandos disponibles. |
| `estado` | Consulta LED, pulsador, sensor y periodo de temporizadores. |
| `tareas` | Muestra las tareas y el uso de CPU. |
| `led off` | Apaga el LED. |
| `led medio` | Establece brillo intermedio. |
| `led on` | Establece brillo máximo. |
| `led fade` | Inicia una transición. |
| `led next` | Selecciona el siguiente modo. |
| `led duty N` | Configura el duty entre 0 y 100 %. |
| `carga stop` | Detiene el cálculo de las tareas de carga. |
| `carga turnos` | Activa el modo turnos. |
| `carga inanicion` | Activa el modo inanición. |
| `carga corregida` | Recupera el bloqueo de la tarea prioritaria. |
| `periodica` | Consulta los resúmenes de adquisición del sensor. |
| `timers resumen` | Consulta las estadísticas de temporizadores. |
| `timers periodo N` | Configura el periodo entre 5 y 1000 ms. |
| `p1 mutex on` | Activa el mutex del registro. |
| `p1 mutex off` | Desactiva el mutex. |
| `p1 espera N` | Configura la espera entre campos, de 0 a 100 ms. |
| `p1 cuentas` | Consulta las estadísticas de P1. |
| `p1 cero` | Reinicia las estadísticas de P1. |
| `p2 semaforo` | Ejecuta P2 con semáforo binario. |
| `p2 mutex` | Ejecuta P2 con mutex. |
| `p2 semaforo B M` | Ejecuta P2 con las duraciones indicadas. |
| `p2 mutex B M` | Ejecuta P2 con las duraciones indicadas. |
| `p3 latencia` | Consulta las estadísticas de latencia. |
| `p3 latencia cero` | Reinicia las estadísticas de latencia. |
| `p3 flancos` | Consulta el contador de flancos. |
| `p3 flancos cero` | Lee y reinicia el contador de flancos. |
| `p4 cuentas` | Consulta las estadísticas de la cola. |

Los parámetros B y M de P2 se expresan en milisegundos,
con valores entre 1 y 200. Los valores por defecto son
50 y 100 ms.

La consola muestra el comando completo antes de ejecutarlo,
facilitando la interpretación de las evidencias.

Como limitación, no se implementa todavía la edición mediante
la tecla de retroceso. Por este motivo, la última consulta de
`p1 cuentas` de la integración complementaria fue rechazada.

## 12. Arquitectura de las ideas de proyecto

### Chicaiza Freddy

Pendiente de incorporar la propuesta individual.

| Recurso o mensaje | Productor | Consumidor | Mecanismo y justificación |
|---|---|---|---|
| Pendiente | - | - | - |

### Figueroa Erick

Pendiente de incorporar la propuesta individual.

| Recurso o mensaje | Productor | Consumidor | Mecanismo y justificación |
|---|---|---|---|
| Pendiente | - | - | - |

Para cada propuesta se deben concretar las prioridades y
afinidades de las tareas, los puntos de medida de latencia
y la tarea propietaria de cada salida.

## 13. Referencias y asistencia

### Material docente

- Guion del Taller 3, versión 1.2, 27 de noviembre de 2026.
- T3 - Sesión de preparación.
- Material docente de la Unidad 4, sesiones 1 a 6.
- Componentes y material de los talleres anteriores.

### Documentación técnica

- [Documentación oficial de ESP-IDF para ESP32-S3](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/):
  configuración, tareas, GPIO, sincronización y Task Watchdog.
- [Documentación oficial de FreeRTOS](https://www.freertos.org/Documentation):
  mutex, semáforos, colas, tareas y notificaciones.
- Bosch Sensortec, BME280 Datasheet: registros, calibración
  y fórmulas de compensación utilizadas en el controlador.
- [Repositorio del Taller 2](https://github.com/erickfi/T2_CHICAIZA_FIGUEROA):
  componentes reutilizados y adaptados.

### Herramientas de asistencia

Se ha utilizado ChatGPT (OpenAI) como herramienta de asistencia
para el análisis del guion, propuestas de implementación de
P1 a P4, integración de componentes, revisión de código,
preparación de pruebas, análisis de resultados y redacción
de la documentación técnica.

La revisión, compilación, montaje, ejecución de las pruebas
y publicación del código corresponden a los integrantes
del equipo.

Los resultados experimentales proceden de los archivos
guardados en el repositorio.