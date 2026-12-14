#include "headers/move.hpp"

namespace MoveUtil {

std::string toUCI(const Move &m) {
    std::string s = {char('a' + fileOf(m.from)), char('1' + rankOf(m.from)),
                     char('a' + fileOf(m.to)), char('1' + rankOf(m.to))};
    if (isPromoFlag(m.flag)) s += "nbrq"[m.flag & 3];
    return s;
}

} // namespace MoveUtil
