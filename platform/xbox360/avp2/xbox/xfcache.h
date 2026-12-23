/* avp360: cache de leitura dos arquivos grandes (.rez). Blocos de 64 KB compartilhados por quem abrir o mesmo arquivo,
 * descarte do usado ha mais tempo, leitura antecipada em outro nucleo quando o acesso e sequencial, e leituras grandes
 * direto no destino. O fread do newlib lia de 1 em 1 KB: cada MB eram mil idas ao pendrive. So leitura. */
#ifndef AVP360_XFCACHE_H
#define AVP360_XFCACHE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* >= 0: identificador; -1: nao abriu. Abrir o mesmo caminho de novo devolve o mesmo, com contagem. */
int xfc_open(const char *path);
void xfc_close(int file);
uint32_t xfc_size(int file);
/* Bytes lidos (menos que n so no fim do arquivo ou com o disco fora). Pode ser chamada de qualquer thread. */
uint32_t xfc_read(int file, uint32_t offset, void *dst, uint32_t n);
/* Devolve ao heap os blocos parados (metade; com all, todos menos alguns). Bytes soltos. Nunca espera a trava. */
uint32_t xfc_trim(int all);
/* Desde a ultima chamada: leituras pedidas, idas ao disco, KB lidos do disco, ms que alguem esperou pelo disco. */
void xfc_stats(uint32_t *calls, uint32_t *disk, uint32_t *kb, uint32_t *wait_ms);
#ifdef __cplusplus
}
#endif
#endif