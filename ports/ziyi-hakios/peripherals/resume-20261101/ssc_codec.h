#ifndef SSC_CODEC_H
#define SSC_CODEC_H
#include <stddef.h>
#include <stdint.h>
/* Pinned upstream profile, not a discovered/bound endpoint. */
#define SSC_SCHEMA_SERVICE 400u
#define SSC_SCHEMA_MAJOR 1u
#define SSC_SCHEMA_MINOR 7u
#define SSC_REQUEST 0x20u
#define SSC_REPORT 0x21u
#define SSC_JUMBO_REPORT 0x22u
#define SSC_SUID_REQ 512u
#define SSC_SUID_EVENT 768u
#define SSC_DISCOVERY_DONE 769u
#define SSC_MAX_TYPE 63u
#define SSC_MAX_SUIDS 32u
#define SSC_MAX_EVENTS 16u
#define SSC_MAX_BODY 10256u
#define SSC_LOOKUP_UID UINT64_C(0xabababababababab)
enum { SSC_OK=0, SSC_INVALID=-1, SSC_LIMIT=-2, SSC_UNSUPPORTED=-3 };
typedef struct { uint64_t low, high; } ssc_suid;
typedef struct {
 uint32_t message_id; uint64_t timestamp;
 char data_type[SSC_MAX_TYPE+1]; size_t data_type_len, suid_count;
 ssc_suid suids[SSC_MAX_SUIDS];
} ssc_event;
typedef struct {
 uint64_t client_id; ssc_suid source; size_t event_count;
 ssc_event events[SSC_MAX_EVENTS];
} ssc_report;
typedef struct {
 uint16_t result, error; uint64_t client_id; uint32_t sns_result;
 unsigned has_client_id, has_sns_result;
} ssc_response;
/* QMI TLV BODY only: no QMI/QRTR header, transaction, endpoint or I/O.
 * Outputs are unchanged on failure (written is set to zero).
 * Buffers must not overlap. Type is explicit-length printable ASCII.
 * Decoder rejects duplicate singular fields, noncanonical varints and groups.
 * Unknown scalar/length-delimited fields are skipped. Unknown event IDs fail.
 */
int ssc_encode_lookup(const char *type, size_t len, unsigned updates,
 unsigned default_only, uint8_t *out, size_t cap, size_t *written);
int ssc_decode_response(uint16_t message_id, const uint8_t *p, size_t n,
 ssc_response *out);
int ssc_decode_report(uint16_t message_id, const uint8_t *p, size_t n,
 ssc_report *out);
/* out and scratch must be distinct, nonoverlapping caller-owned objects.
 * scratch is mutable on failure; out is transactional. No large local frame. */
int ssc_decode_report_scratch(uint16_t message_id, const uint8_t *p, size_t n,
 ssc_report *out, ssc_report *scratch);
#endif
