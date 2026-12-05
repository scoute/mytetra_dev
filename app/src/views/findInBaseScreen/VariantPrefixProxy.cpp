#include "views/findInBaseScreen/VariantPrefixProxy.h"
#include "libraries/SearchVariants.h"


VariantPrefixProxy::VariantPrefixProxy(QObject *parent)
    : QSortFilterProxyModel(parent)
{
}


// Префиксы набранного куска. Схлопнутые формы считаются один раз
// здесь, а не на каждой из 200k+ строк словаря.
// Схлопывается КАЖДЫЙ префикс, а не только изменившиеся: схлопнутая
// строка сверяется со схлопнутыми префиксами, и мед там тоже нужен
void VariantPrefixProxy::setPrefixes(const QStringList &prefixes)
{
    m_prefixes=prefixes;
    m_foldedPrefixes.clear();

    foreach(const QString &prefix, prefixes)
    {
        const QString folded=SearchVariants::foldSearch(prefix);

        if(!m_foldedPrefixes.contains(folded))
            m_foldedPrefixes << folded;
    }

    invalidateFilter();
}


// Строка подходит если содержит любой префикс (регистр не важен).
// Второй шанс по схлопнутому: сырое не совпало, а схлопнутое да.
// Схлопнутая строка считается лениво и только если в словаре вообще
// есть что схлопывать: большинство строк мимо первого же contains
bool VariantPrefixProxy::filterAcceptsRow(int sourceRow,
                                         const QModelIndex &sourceParent) const
{
    if(m_prefixes.isEmpty())
        return false;

    const QModelIndex index=sourceModel()->index(sourceRow, 0, sourceParent);

    if(!index.isValid())
        return false;

    const QString text=index.data(Qt::DisplayRole).toString();

    foreach(const QString &prefix, m_prefixes)
        if(text.contains(prefix, Qt::CaseInsensitive))
            return true;

    if(m_foldedPrefixes.isEmpty())
        return false;

    const QString foldedText=SearchVariants::foldSearch(text);

    if(foldedText==text)
        return false;

    foreach(const QString &foldedPrefix, m_foldedPrefixes)
        if(foldedText.contains(foldedPrefix, Qt::CaseInsensitive))
            return true;

    return false;
}
