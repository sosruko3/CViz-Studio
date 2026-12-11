#pragma once

#include <QRegularExpression>
#include <QString>

namespace cviz {

/**
 * Compacts verbose Intel x86-64 disassembly operands for narrow sidebars and inline drawers:
 *   "mov    qword ptr [rbp - 0x10], rax" -> "mov [rbp-0x10], rax"
 */
inline QString compactIntelAsm(const QString& text) {
    QString out = text.trimmed();
    static const QRegularExpression rePtrQual(
        QStringLiteral("\\b(?:qword|dword|word|byte|xmmword|ymmword|zmmword|tbyte)\\s+ptr\\s+")
    );
    out.replace(rePtrQual, QString());

    static const QRegularExpression reMemSpaceBeforeOp(QStringLiteral("\\[\\s+"));
    static const QRegularExpression reMemSpaceAfterOp(QStringLiteral("\\s+\\]"));
    static const QRegularExpression reMemPlusMinus(QStringLiteral("\\s*([+-])\\s*"));
    static const QRegularExpression reMultiSpace(QStringLiteral("\\s{2,}"));

    // Normalize whitespace inside [...] memory operands while leaving mnemonics untouched
    int openIdx = out.indexOf('[');
    while (openIdx >= 0) {
        const int closeIdx = out.indexOf(']', openIdx + 1);
        if (closeIdx < 0) break;
        QString inner = out.mid(openIdx + 1, closeIdx - openIdx - 1).trimmed();
        inner.replace(reMemPlusMinus, QStringLiteral("\\1"));
        out.replace(openIdx + 1, closeIdx - openIdx - 1, inner);
        openIdx = out.indexOf('[', openIdx + inner.size() + 2);
    }

    out.replace(reMemSpaceBeforeOp, QStringLiteral("["));
    out.replace(reMemSpaceAfterOp, QStringLiteral("]"));
    out.replace(reMultiSpace, QStringLiteral(" "));
    return out;
}

} // namespace cviz
