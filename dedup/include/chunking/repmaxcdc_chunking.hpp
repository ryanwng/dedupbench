#ifndef _REPMAXCDC_CHUNKING_
#define _REPMAXCDC_CHUNKING_

#include "chunking_common.hpp"
#include "config.hpp"
#include "maxcdc_chunking.hpp"

class RepMaxCDC_Chunking : public virtual Chunking_Technique {
    /**
     * @brief Class implementing RepMaxCDC (Schouten, "Content-Defined
     * Chunking with tight chunk size bounds", 2026). Ported from
     * github.com/buildbarn/go-cdc (Apache-2.0). RecMaxCDC is RepMaxCDC with
     * horizon_size = buffer_size - 2 * min_block_size.
     *
     */

   private:
    uint64_t min_block_size;
    uint64_t horizon_size;

    // Completed chunk sizes in reverse order, ready to pop without hashing.
    std::vector<uint64_t> complete_chunks;
    // Increasing record-hash cut offsets relative to the end of the last
    // complete chunk plus min_block_size; the final entry is the scan offset.
    std::vector<uint64_t> incomplete_chunks;
    uint64_t current_hash = 0;
    uint64_t best_hash = 0;

    void reset_chunking_state() override;

    /**
     * @brief finds the next cut point in an array of bytes
     * @param buff: the buff to find the cutpoint in.
     * @param size: the size of the buffer
     * @return: cutpoint position in the buffer
     * Calls must consume the previous cut and preserve the remaining input.
     */
    uint64_t find_cutpoint(char* buff, uint64_t size) override;

   public:
    /**
     * @brief Defines all parameters based on values from the config file
     * @return: void
     */
    RepMaxCDC_Chunking(const Config& config);
};

#endif
