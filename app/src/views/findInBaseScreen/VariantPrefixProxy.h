#ifndef _VARIANTPREFIXPROXY_H_
#define _VARIANTPREFIXPROXY_H_

#include <QSortFilterProxyModel>
#include <QStringList>

// Прокси над словарем автодополнения поиска (см. 264).
// QCompleter умеет только буквальный contains-фильтр по своему
// префиксу, поэтому OR-варианты (чужая раскладка, транслит) ему
// не скормить: completer работает витриной с пустым префиксом,
// а отбирает этот прокси. Совпадение подстрокой как раньше,
// но набранное расширяется вариантами: клип подсказывает clipper,
// dtn подсказывает ветку. Схлопнутые формы (мед->мёд) тоже в игре.
class VariantPrefixProxy : public QSortFilterProxyModel
{
    Q_OBJECT

public:

    explicit VariantPrefixProxy(QObject *parent=nullptr);

    // Префиксы набранного куска (см. SearchVariants::completionPrefixes).
    // Пустой список значит совпадений нет
    void setPrefixes(const QStringList &prefixes);

protected:

    bool filterAcceptsRow(int sourceRow,
                          const QModelIndex &sourceParent) const override;

private:

    QStringList m_prefixes;
    QStringList m_foldedPrefixes;
};

#endif /* _VARIANTPREFIXPROXY_H_ */
