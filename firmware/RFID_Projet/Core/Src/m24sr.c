/*
 * m24sr.c - Driver minimal M24SR64-Y (protocole ISO 7816 sur I2C)
 */
#include "m24sr.h"
#include <string.h>

#define M24SR_ADDR  0xAC            /* adresse I2C (format HAL, 8 bits) */

static I2C_HandleTypeDef *m_i2c;
static uint8_t block_nb = 0x02;     /* numéro de bloc I-Block (alterne 0x02 / 0x03) */

/* CRC ISO 14443-A (ajouté à chaque trame) */
static uint16_t crc_calc(const uint8_t *d, uint16_t len)
{
    uint16_t crc = 0x6363;
    for (uint16_t i = 0; i < len; i++) {
        uint8_t b = d[i];
        b ^= (uint8_t)(crc & 0xFF);
        b ^= (uint8_t)(b << 4);
        crc = (uint16_t)((crc >> 8) ^ ((uint16_t)b << 8) ^ ((uint16_t)b << 3) ^ ((uint16_t)b >> 4));
    }
    return crc;
}
static void crc_append(uint8_t *d, uint16_t len)
{
    uint16_t c = crc_calc(d, len);
    d[len] = (uint8_t)(c & 0xFF);
    d[len + 1] = (uint8_t)(c >> 8);
}
static int crc_ok(const uint8_t *d, uint16_t len)
{
    uint16_t c = crc_calc(d, (uint16_t)(len - 2));
    return d[len - 2] == (uint8_t)(c & 0xFF) && d[len - 1] == (uint8_t)(c >> 8);
}

/* Le M24SR ne répond pas (NACK) tant qu'il travaille : on réessaie */
static int i2c_send(uint8_t *f, uint16_t len)
{
    for (int i = 0; i < 20; i++) {
        if (HAL_I2C_Master_Transmit(m_i2c, M24SR_ADDR, f, len, 10) == HAL_OK) return 0;
        HAL_Delay(1);
    }
    return -1;
}
static int i2c_recv(uint8_t *r, uint16_t len)
{
    uint32_t t0 = HAL_GetTick();
    while (HAL_GetTick() - t0 < 100) {
        if (HAL_I2C_Master_Receive(m_i2c, M24SR_ADDR, r, len, 10) == HAL_OK) return 0;
        HAL_Delay(1);
    }
    return -1;
}

/* Envoie une commande APDU et récupère dataLen octets de réponse + statut 90 00 */
static int apdu(const uint8_t *cmd, uint8_t cmdLen, uint8_t *data, uint8_t dataLen)
{
    uint8_t f[40], r[64];
    uint16_t rlen = (uint16_t)(1 + dataLen + 2 + 2);   /* PCB + données + SW1 SW2 + CRC */

    if (cmdLen > 35 || rlen > sizeof r) return -1;
    f[0] = block_nb;
    memcpy(f + 1, cmd, cmdLen);
    crc_append(f, (uint16_t)(1 + cmdLen));
    if (i2c_send(f, (uint16_t)(cmdLen + 3))) return -1;

    for (int tries = 0; tries < 5; tries++) {
        if (i2c_recv(r, rlen)) return -1;
        if ((r[0] & 0xF7) == 0xF2) {          /* demande de délai (WTX) : on accepte */
            uint8_t w[4] = { 0xF2, r[1] };
            crc_append(w, 2);
            if (i2c_send(w, 4)) return -1;
            continue;
        }
        break;
    }
    if (!crc_ok(r, rlen)) return -2;
    block_nb ^= 0x01;
    if (r[1 + dataLen] != 0x90 || r[2 + dataLen] != 0x00) return -3;
    if (data && dataLen) memcpy(data, r + 1, dataLen);
    return 0;
}

/* Ouvre une session I2C (échoue si le téléphone est en train de communiquer) */
static int session_open(void)
{
    uint8_t get_session = 0x26;
    if (HAL_I2C_Master_Transmit(m_i2c, M24SR_ADDR, &get_session, 1, 10) != HAL_OK) return -1;
    HAL_Delay(1);
    block_nb = 0x02;

    static const uint8_t sel_app[]  = { 0x00, 0xA4, 0x04, 0x00, 0x07, 0xD2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x01, 0x00 };
    static const uint8_t sel_ndef[] = { 0x00, 0xA4, 0x00, 0x0C, 0x02, 0x00, 0x01 };
    if (apdu(sel_app, sizeof sel_app, NULL, 0)) return -1;
    if (apdu(sel_ndef, sizeof sel_ndef, NULL, 0)) return -1;
    return 0;
}

/* Ferme la session : rend la main au NFC du téléphone */
static void session_close(void)
{
    uint8_t f[3] = { 0xC2 }, r[3];
    crc_append(f, 1);
    if (i2c_send(f, 3) == 0) i2c_recv(r, 3);
}

static int read_binary(uint16_t off, uint8_t *dst, uint8_t len)
{
    uint8_t cmd[5] = { 0x00, 0xB0, (uint8_t)(off >> 8), (uint8_t)off, len };
    return apdu(cmd, 5, dst, len);
}

void M24SR_Init(I2C_HandleTypeDef *hi2c)
{
    m_i2c = hi2c;
    HAL_GPIO_WritePin(M24SR_RFDIS_PORT, M24SR_RFDIS_PIN, GPIO_PIN_RESET);  /* RF activé */
}

int M24SR_ReadText(char *out, uint16_t max)
{
    uint8_t msg[128];
    uint8_t nlen_b[2];
    uint16_t nlen;
    int ret = -1;

    if (session_open()) { session_close(); return -1; }

    if (read_binary(0, nlen_b, 2)) goto end;
    nlen = (uint16_t)((nlen_b[0] << 8) | nlen_b[1]);
    if (nlen == 0) { ret = 0; goto end; }
    if (nlen > sizeof msg) nlen = sizeof msg;

    for (uint16_t off = 0; off < nlen; off += 32) {
        uint8_t n = (uint8_t)((nlen - off) > 32 ? 32 : (nlen - off));
        if (read_binary((uint16_t)(2 + off), msg + off, n)) goto end;
    }

    /* Décodage du 1er enregistrement NDEF : type "T" (texte) */
    {
        uint8_t hdr = msg[0];
        uint8_t type_len = msg[1];
        uint16_t idx, pay_len, id_len = 0;
        if ((hdr & 0x07) != 0x01) { ret = -4; goto end; }       /* TNF "well-known" */
        if (hdr & 0x10) { pay_len = msg[2]; idx = 3; }           /* short record */
        else { pay_len = (uint16_t)((msg[4] << 8) | msg[5]); idx = 6; }
        if (hdr & 0x08) id_len = msg[idx++];
        if (type_len != 1 || msg[idx] != 'T') { ret = -4; goto end; }
        idx = (uint16_t)(idx + type_len + id_len);
        if (idx + pay_len > nlen || pay_len < 1) { ret = -4; goto end; }

        uint8_t lang_len = msg[idx] & 0x3F;
        uint16_t txt_len = (uint16_t)(pay_len - 1 - lang_len);
        if (txt_len >= max) txt_len = (uint16_t)(max - 1);
        memcpy(out, msg + idx + 1 + lang_len, txt_len);
        out[txt_len] = '\0';
        ret = txt_len;
    }
end:
    session_close();
    return ret;
}

int M24SR_Clear(void)
{
    static const uint8_t upd[] = { 0x00, 0xD6, 0x00, 0x00, 0x02, 0x00, 0x00 };  /* NLEN = 0 */
    int ret = -1;
    if (session_open() == 0) ret = apdu(upd, sizeof upd, NULL, 0);
    session_close();
    return ret;
}

static int update_binary(uint16_t off, const uint8_t *src, uint8_t len)
{
    uint8_t cmd[35];
    if (len > 30) return -1;
    cmd[0] = 0x00; cmd[1] = 0xD6; cmd[2] = (uint8_t)(off >> 8); cmd[3] = (uint8_t)off; cmd[4] = len;
    memcpy(cmd + 5, src, len);
    return apdu(cmd, (uint8_t)(5 + len), NULL, 0);
}

int M24SR_WriteURI(const char *uri)
{
    uint8_t msg[128];
    uint8_t prefixe = 0x00;              /* 0x00 = adresse écrite en entier */
    uint16_t n, i;
    int ret = -1;

    if (strncmp(uri, "https://", 8) == 0)     { prefixe = 0x04; uri += 8; }
    else if (strncmp(uri, "http://", 7) == 0) { prefixe = 0x03; uri += 7; }

    n = (uint16_t)strlen(uri);
    if (n + 5 > sizeof msg) return -1;

    /* Enregistrement NDEF : MB=1 ME=1 SR=1 TNF=1 (well-known), type "U" */
    msg[0] = 0xD1;
    msg[1] = 0x01;                     /* longueur du type   */
    msg[2] = (uint8_t)(n + 1);         /* longueur des données */
    msg[3] = 'U';
    msg[4] = prefixe;
    memcpy(msg + 5, uri, n);
    n = (uint16_t)(n + 5);

    if (session_open()) { session_close(); return -1; }

    /* 1) longueur à 0 pendant l'écriture, 2) le message, 3) la vraie longueur */
    uint8_t zero[2] = { 0, 0 };
    if (update_binary(0, zero, 2)) goto fin;
    for (i = 0; i < n; i += 30) {
        uint8_t part = (uint8_t)((n - i) > 30 ? 30 : (n - i));
        if (update_binary((uint16_t)(2 + i), msg + i, part)) goto fin;
    }
    uint8_t lg[2] = { (uint8_t)(n >> 8), (uint8_t)n };
    if (update_binary(0, lg, 2)) goto fin;
    ret = 0;
fin:
    session_close();
    return ret;
}
