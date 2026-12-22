#include "Dialogs.h"

#include "ui_NewImageDialog.h"
#include "ui_ResizeSkewDialog.h"

#include <QtMath>

NewImageDialog::NewImageDialog(QWidget *parent)
    : QDialog(parent), ui(new Ui::NewImageDialog)
{
    ui->setupUi(this);
}

NewImageDialog::~NewImageDialog() { delete ui; }
QSize NewImageDialog::imageSize() const { return QSize(ui->spinW->value(), ui->spinH->value()); }
int NewImageDialog::background() const { return ui->comboBg->currentIndex(); }

ResizeSkewDialog::ResizeSkewDialog(const QSize &baseSize, Mode mode, QWidget *parent)
    : QDialog(parent), ui(new Ui::ResizeSkewDialog), m_base(baseSize)
{
    ui->setupUi(this);
    ui->spinPxW->setValue(baseSize.width());
    ui->spinPxH->setValue(baseSize.height());

    auto percentMode = [this](bool on) {
        ui->spinPctH->setEnabled(on); ui->spinPctV->setEnabled(on);
        ui->spinPxW->setEnabled(!on); ui->spinPxH->setEnabled(!on);
    };
    connect(ui->radioPercent, &QRadioButton::toggled, this, percentMode);
    percentMode(true);

    connect(ui->spinPctH, &QSpinBox::valueChanged, this, [this] { syncFromPercent(); });
    connect(ui->spinPctV, &QSpinBox::valueChanged, this, [this] { syncFromPercent(); });
    connect(ui->spinPxW, &QSpinBox::valueChanged, this, [this](int v) {
        if (m_busy) return;
        if (ui->chkKeepAspect->isChecked()) { m_busy = true; ui->spinPxH->setValue(qMax(1, qRound(double(v) * m_base.height() / m_base.width()))); m_busy = false; }
        syncFromPixels();
    });
    connect(ui->spinPxH, &QSpinBox::valueChanged, this, [this](int v) {
        if (m_busy) return;
        if (ui->chkKeepAspect->isChecked()) { m_busy = true; ui->spinPxW->setValue(qMax(1, qRound(double(v) * m_base.width() / m_base.height()))); m_busy = false; }
        syncFromPixels();
    });
    connect(ui->chkKeepAspect, &QCheckBox::toggled, this, [this](bool on) {
        if (on) { m_busy = true; ui->spinPctV->setValue(ui->spinPctH->value()); m_busy = false; syncFromPercent(); }
    });

    if (mode == Mode::CanvasSize) {                       // só pixels, sem inclinação
        setWindowTitle(tr("Tamanho da tela"));
        ui->groupResize->setTitle(tr("Tamanho da tela"));
        ui->radioPixels->setChecked(true);
        ui->radioPercent->hide();
        ui->lbl_pctH->hide(); ui->lbl_pctV->hide(); ui->spinPctH->hide(); ui->spinPctV->hide();
        ui->chkKeepAspect->setChecked(false);
        ui->groupSkew->hide();
    }
    adjustSize();
}

ResizeSkewDialog::~ResizeSkewDialog() { delete ui; }

void ResizeSkewDialog::syncFromPercent()
{
    if (m_busy) return;
    m_busy = true;
    if (ui->chkKeepAspect->isChecked() && sender() == ui->spinPctH) ui->spinPctV->setValue(ui->spinPctH->value());
    else if (ui->chkKeepAspect->isChecked() && sender() == ui->spinPctV) ui->spinPctH->setValue(ui->spinPctV->value());
    ui->spinPxW->setValue(qMax(1, qRound(m_base.width() * ui->spinPctH->value() / 100.0)));
    ui->spinPxH->setValue(qMax(1, qRound(m_base.height() * ui->spinPctV->value() / 100.0)));
    m_busy = false;
}

void ResizeSkewDialog::syncFromPixels()
{
    if (m_busy) return;
    m_busy = true;
    ui->spinPctH->setValue(qBound(1, qRound(100.0 * ui->spinPxW->value() / m_base.width()), 500));
    ui->spinPctV->setValue(qBound(1, qRound(100.0 * ui->spinPxH->value() / m_base.height()), 500));
    m_busy = false;
}

QSize ResizeSkewDialog::newSize() const { return QSize(ui->spinPxW->value(), ui->spinPxH->value()); }
double ResizeSkewDialog::skewHorizontal() const { return ui->spinSkewH->value(); }
double ResizeSkewDialog::skewVertical() const { return ui->spinSkewV->value(); }
