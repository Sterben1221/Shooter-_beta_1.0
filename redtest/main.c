/*
 * DEAD LOCK PROTOCOL - PRUEBA DE RED (paso 1 del online)
 *
 * Programa aparte del juego: solo comprueba que dos consolas/emuladores
 * se puedan mandar mensajes por la red local (UDP broadcast, puerto 5555).
 *
 * - Cada equipo manda un "HOLA" cada medio segundo.
 * - X      : manda un mensaje "BOTON X"
 * - CIRCULO: manda un mensaje "BOTON O"
 * - En pantalla se ve lo que llega del otro equipo.
 *
 * En ARMSX2 / NetherSX2 / PCSX2: activar "Enable DEV9 Ethernet", API "Sockets".
 */
#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <sbv_patches.h>
#include <debug.h>
#include <libpad.h>
#include <netman.h>
#include <ps2ip.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>

extern unsigned char DEV9_irx[];
extern unsigned int size_DEV9_irx;
extern unsigned char NETMAN_irx[];
extern unsigned int size_NETMAN_irx;
extern unsigned char SMAP_irx[];
extern unsigned int size_SMAP_irx;

#define PUERTO 5555
#define MAGIA  0x31504C44u      /* "DLP1" */

typedef struct {
    u32 magia;
    u32 id;                     /* numero al azar de cada equipo */
    u32 seq;                    /* contador de mensajes */
    char texto[32];
} Paquete;

/* ------------------------------------------------------------------ */
/* Espera simple                                                       */
/* ------------------------------------------------------------------ */
static void esperar_ms(int ms)
{
    clock_t fin = clock() + (clock_t)((long long)ms * CLOCKS_PER_SEC / 1000);
    while (clock() < fin) { }
}

/* ------------------------------------------------------------------ */
/* Red                                                                 */
/* ------------------------------------------------------------------ */
static int enlace_arriba(void)
{
    return NetManIoctl(NETMAN_NETIF_IOCTL_GET_LINK_STATUS, NULL, 0, NULL, 0)
           == NETMAN_NETIF_ETH_LINK_STATE_UP;
}

static int dhcp_listo(void)
{
    t_ip_info info;
    if (ps2ip_getconfig("sm0", &info) < 0) return 0;
    return info.dhcp_status == DHCP_STATE_BOUND;
}

static int esperar(int (*f)(void), int segundos)
{
    int i;
    for (i = 0; i < segundos * 10; i++) {
        if (f()) return 1;
        esperar_ms(100);
    }
    return 0;
}

static int red_iniciar(char *ip_txt)
{
    struct ip4_addr ip, nm, gw;
    t_ip_info info;

    SifExecModuleBuffer(DEV9_irx, size_DEV9_irx, 0, NULL, NULL);
    SifExecModuleBuffer(NETMAN_irx, size_NETMAN_irx, 0, NULL, NULL);
    SifExecModuleBuffer(SMAP_irx, size_SMAP_irx, 0, NULL, NULL);
    NetManInit();

    ip4_addr_set_zero(&ip);
    ip4_addr_set_zero(&nm);
    ip4_addr_set_zero(&gw);
    ps2ipInit(&ip, &nm, &gw);

    /* pedir IP automatica (DHCP) */
    if (ps2ip_getconfig("sm0", &info) >= 0) {
        info.dhcp_enabled = 1;
        ps2ip_setconfig(&info);
    }

    scr_printf("  Esperando cable de red (DEV9)...\n");
    if (!esperar(enlace_arriba, 10)) {
        scr_printf("  ERROR: no hay red.\n");
        scr_printf("  Activa 'Enable DEV9 Ethernet' (API Sockets)\n");
        return 0;
    }
    scr_printf("  Pidiendo IP (DHCP)...\n");
    if (!esperar(dhcp_listo, 15)) {
        scr_printf("  ERROR: no llego la IP por DHCP.\n");
        return 0;
    }
    if (ps2ip_getconfig("sm0", &info) >= 0) {
        struct ip4_addr *a = (struct ip4_addr *)&info.ipaddr;
        sprintf(ip_txt, "%d.%d.%d.%d", ip4_addr1(a), ip4_addr2(a), ip4_addr3(a), ip4_addr4(a));
    }
    return 1;
}

static int sock = -1;
static struct sockaddr_in destino;

static int socket_abrir(void)
{
    struct sockaddr_in yo;
    int si = 1;

    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) return 0;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &si, sizeof(si));

    memset(&yo, 0, sizeof(yo));
    yo.sin_family = AF_INET;
    yo.sin_port = htons(PUERTO);
    yo.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, (struct sockaddr *)&yo, sizeof(yo)) < 0) return 0;

    fcntl(sock, F_SETFL, O_NONBLOCK);          /* recvfrom no se queda trabado */

    memset(&destino, 0, sizeof(destino));
    destino.sin_family = AF_INET;
    destino.sin_port = htons(PUERTO);
    destino.sin_addr.s_addr = htonl(0xFFFFFFFFu); /* 255.255.255.255 = todos */
    return 1;
}

static u32 mi_id, mi_seq;

static void enviar(const char *texto)
{
    Paquete p;
    memset(&p, 0, sizeof(p));
    p.magia = MAGIA;
    p.id = mi_id;
    p.seq = ++mi_seq;
    strncpy(p.texto, texto, sizeof(p.texto) - 1);
    sendto(sock, &p, sizeof(p), 0, (struct sockaddr *)&destino, sizeof(destino));
}

/* ------------------------------------------------------------------ */
/* Control                                                             */
/* ------------------------------------------------------------------ */
static char padBuf[256] __attribute__((aligned(64)));
static int padOk = 0;

static void pad_iniciar(void)
{
    int i, st;
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    padInit(0);
    if (padPortOpen(0, 0, padBuf) == 0) return;
    padOk = 1;
    for (i = 0; i < 2000000; i++) {
        st = padGetState(0, 0);
        if (st == PAD_STATE_STABLE || st == PAD_STATE_FINDCTP1) break;
    }
}

static u32 pad_leer(void)
{
    struct padButtonStatus b;
    int st;
    if (!padOk) return 0;
    st = padGetState(0, 0);
    if (st != PAD_STATE_STABLE && st != PAD_STATE_FINDCTP1) return 0;
    if (padRead(0, 0, &b) == 0) return 0;
    return 0xffff ^ b.btns;
}

/* ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    char ip_txt[20] = "?";
    char ultimo[40] = "(nada todavia)";
    u32 otro_id = 0, recibidos = 0, enviados = 0, ult_btn = 0;
    clock_t prox_hola, ult_llegada = 0, prox_pantalla;
    int conectado;

    /* reiniciar el IOP y preparar los servicios */
    SifInitRpc(0);
    while (!SifIopReset("", 0)) { }
    while (!SifIopSync()) { }
    SifInitRpc(0);
    SifLoadFileInit();
    SifInitIopHeap();
    sbv_patch_enable_lmb();

    init_scr();
    scr_printf("\n  DEAD LOCK PROTOCOL - PRUEBA DE RED\n\n");

    pad_iniciar();

    if (!red_iniciar(ip_txt)) { SleepThread(); return 0; }
    if (!socket_abrir()) {
        scr_printf("  ERROR: no se pudo abrir el puerto %d\n", PUERTO);
        SleepThread();
        return 0;
    }

    srand((unsigned)clock() ^ 0x5A17u);
    mi_id = ((u32)rand() << 16) ^ (u32)rand() ^ (u32)clock();
    if (mi_id == 0) mi_id = 1;

    prox_hola = clock();
    prox_pantalla = clock();

    for (;;) {
        Paquete p;
        struct sockaddr_in de;
        socklen_t de_len;
        int n;
        u32 btn, nuevo;
        clock_t ahora = clock();

        /* 1) mandar HOLA cada medio segundo */
        if (ahora >= prox_hola) {
            enviar("HOLA");
            enviados++;
            prox_hola = ahora + CLOCKS_PER_SEC / 2;
        }

        /* 2) botones */
        btn = pad_leer();
        nuevo = btn & ~ult_btn;
        ult_btn = btn;
        if (nuevo & PAD_CROSS)  { enviar("BOTON X"); enviados++; }
        if (nuevo & PAD_CIRCLE) { enviar("BOTON O"); enviados++; }

        /* 3) leer todo lo que haya llegado */
        for (;;) {
            de_len = sizeof(de);
            n = recvfrom(sock, &p, sizeof(p), 0, (struct sockaddr *)&de, &de_len);
            if (n <= 0) break;
            if (n != (int)sizeof(p) || p.magia != MAGIA) continue;
            if (p.id == mi_id) continue;              /* es mi propio mensaje */
            p.texto[sizeof(p.texto) - 1] = 0;
            otro_id = p.id;
            recibidos++;
            ult_llegada = ahora;
            if (strcmp(p.texto, "HOLA") != 0)
                snprintf(ultimo, sizeof(ultimo), "%s (#%u)", p.texto, (unsigned)p.seq);
        }

        /* 4) pantalla (4 veces por segundo) */
        if (ahora >= prox_pantalla) {
            conectado = recibidos > 0 && (ahora - ult_llegada) < 2 * CLOCKS_PER_SEC;
            prox_pantalla = ahora + CLOCKS_PER_SEC / 4;
            scr_clear();
            scr_setXY(0, 1);
            scr_printf("  DEAD LOCK PROTOCOL - PRUEBA DE RED\n\n");
            scr_printf("  Mi IP: %s   Puerto: %d\n", ip_txt, PUERTO);
            scr_printf("  Mi ID: %08X\n\n", (unsigned)mi_id);
            scr_printf("  Enviados:  %u\n", (unsigned)enviados);
            scr_printf("  Recibidos: %u\n\n", (unsigned)recibidos);
            if (conectado)
                scr_printf("  *** CONECTADO con %08X ***\n\n", (unsigned)otro_id);
            else if (recibidos > 0)
                scr_printf("  Se perdio la conexion...\n\n");
            else
                scr_printf("  Buscando al otro jugador...\n\n");
            scr_printf("  Ultimo mensaje: %s\n\n", ultimo);
            scr_printf("  X / CIRCULO = mandar un mensaje\n");
        }
    }
    return 0;
}
