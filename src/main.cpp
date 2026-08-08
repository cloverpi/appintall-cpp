#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

namespace {

struct Candidate {
    QString relativePath;
    int score = 0;
};

QString shellQuote(const QString &value)
{
    QString out = value;
    out.replace("'", "'\\''");
    return "'" + out + "'";
}

QString slugify(QString value)
{
    value = value.toLower();
    value.replace(QRegularExpression("\\.(tar\\.(gz|xz|zst|bz2)|tgz|txz|zip)$", QRegularExpression::CaseInsensitiveOption), "");
    value.replace(QRegularExpression("[-_ ]?(linux|x86_64|amd64|64bit|x64)$", QRegularExpression::CaseInsensitiveOption), "");
    value.replace(QRegularExpression("[-_ ]?v?\\d+(?:[._-]\\d+)*(?:[-_](?:beta|alpha|rc|nightly|release))?$", QRegularExpression::CaseInsensitiveOption), "");
    value.replace(QRegularExpression("[^a-z0-9]+"), "-");
    value.replace(QRegularExpression("^-+|-+$"), "");
    return value.isEmpty() ? "application" : value;
}

QString titleFromSlug(QString value)
{
    value.replace('-', ' ');
    const QStringList words = value.split(' ', Qt::SkipEmptyParts);
    QStringList result;
    for (QString word : words) {
        if (word.compare("ide", Qt::CaseInsensitive) == 0) {
            result << "IDE";
        } else {
            word[0] = word[0].toUpper();
            result << word;
        }
    }
    return result.join(' ');
}

bool runProcess(const QString &program, const QStringList &arguments, QString *error)
{
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForStarted()) {
        if (error) *error = process.errorString();
        return false;
    }
    process.closeWriteChannel();
    if (!process.waitForFinished(-1)) {
        if (error) *error = process.errorString();
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (error) {
            *error = QString::fromUtf8(process.readAllStandardError());
            if (error->trimmed().isEmpty()) *error = QString::fromUtf8(process.readAllStandardOutput());
        }
        return false;
    }
    return true;
}

QString extractionProgram(const QString &archive, QStringList *args)
{
    const QString lower = archive.toLower();
    if (lower.endsWith(".zip")) {
        *args = {"-q", archive};
        return "unzip";
    }
    *args = {"-xf", archive};
    return "tar";
}

QString commonRoot(const QString &extractDir)
{
    QDir dir(extractDir);
    const QFileInfoList entries = dir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
    if (entries.size() == 1 && entries.first().isDir()) return entries.first().absoluteFilePath();
    return extractDir;
}

QList<Candidate> executableCandidates(const QString &root, const QString &appId)
{
    QList<Candidate> result;
    QDirIterator it(root, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString absolute = it.next();
        const QFileInfo info(absolute);
        const QString rel = QDir(root).relativeFilePath(absolute);
        const QString name = info.fileName().toLower();
        const QString relLower = rel.toLower();
        int score = 0;

        if (info.isExecutable()) score += 45;
        if (name.endsWith(".sh")) score += 20;
        if (relLower.startsWith("bin/")) score += 25;
        if (name == appId || name == appId + ".sh") score += 45;
        if (name.contains(appId)) score += 25;
        if (name == "studio.sh" || name == "arduino-ide") score += 70;
        if (name.contains("launcher")) score += 10;

        if (relLower.contains("/jbr/") || relLower.contains("/runtime/") || relLower.contains("/lib/")) score -= 35;
        if (name.contains("uninstall") || name.contains("update") || name.contains("helper") ||
            name.contains("sandbox") || name.contains("crash") || name.contains("test") ||
            name == "java" || name == "fsnotifier") score -= 45;
        if (name.endsWith(".so") || name.contains(".so.")) score -= 100;

        if (score >= 20) result.push_back({rel, score});
    }
    std::sort(result.begin(), result.end(), [](const Candidate &a, const Candidate &b) {
        if (a.score != b.score) return a.score > b.score;
        return a.relativePath.size() < b.relativePath.size();
    });
    if (result.size() > 30) result = result.mid(0, 30);
    return result;
}

QList<Candidate> iconCandidates(const QString &root, const QString &appId)
{
    QList<Candidate> result;
    const QStringList filters = {"*.png", "*.svg", "*.xpm", "*.jpg", "*.jpeg"};
    QDirIterator it(root, filters, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString absolute = it.next();
        const QFileInfo info(absolute);
        const QString rel = QDir(root).relativeFilePath(absolute);
        const QString lower = rel.toLower();
        int score = 0;

        if (lower.contains("icon")) score += 35;
        if (lower.contains("logo")) score += 20;
        if (info.completeBaseName().toLower().contains(appId)) score += 30;
        if (lower.contains("512x512")) score += 60;
        else if (lower.contains("256x256")) score += 50;
        else if (lower.contains("128x128")) score += 40;
        else if (lower.contains("64x64")) score += 20;
        if (lower.endsWith(".svg")) score += 25;
        if (lower.contains("splash") || lower.contains("banner") || lower.contains("installer")) score -= 50;

        QImageReader reader(absolute);
        const QSize size = reader.size();
        if (size.isValid()) {
            const int side = std::min(size.width(), size.height());
            if (side >= 512) score += 40;
            else if (side >= 256) score += 30;
            else if (side >= 128) score += 20;
            if (std::abs(size.width() - size.height()) < 8) score += 15;
        }

        if (score >= 10) result.push_back({rel, score});
    }
    std::sort(result.begin(), result.end(), [](const Candidate &a, const Candidate &b) {
        if (a.score != b.score) return a.score > b.score;
        return a.relativePath.size() < b.relativePath.size();
    });
    if (result.size() > 40) result = result.mid(0, 40);
    return result;
}

bool copyRecursively(const QString &source, const QString &destination, QString *error)
{
    QFileInfo srcInfo(source);
    if (!srcInfo.exists()) {
        if (error) *error = "Source does not exist: " + source;
        return false;
    }
    if (srcInfo.isFile() || srcInfo.isSymLink()) {
        QDir().mkpath(QFileInfo(destination).absolutePath());
        QFile::remove(destination);
        if (!QFile::copy(source, destination)) {
            if (error) *error = "Could not copy " + source + " to " + destination;
            return false;
        }
        QFile::setPermissions(destination, srcInfo.permissions());
        return true;
    }

    QDir().mkpath(destination);
    QDir srcDir(source);
    for (const QFileInfo &entry : srcDir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries)) {
        if (!copyRecursively(entry.absoluteFilePath(), QDir(destination).filePath(entry.fileName()), error)) return false;
    }
    return true;
}

QString desktopEntry(const QString &name, const QString &execPath, const QString &iconPath, const QString &categories)
{
    QString text;
    QTextStream out(&text);
    out << "[Desktop Entry]\n";
    out << "Version=1.0\n";
    out << "Type=Application\n";
    out << "Name=" << name << "\n";
    out << "Exec=" << execPath << " %U\n";
    if (!iconPath.isEmpty()) out << "Icon=" << iconPath << "\n";
    out << "Categories=" << categories << (categories.endsWith(';') ? "" : ";") << "\n";
    out << "Terminal=false\n";
    out << "StartupNotify=true\n";
    return text;
}

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QString archivePath = {})
    {
        setWindowTitle("appinstall");
        resize(980, 720);

        auto *central = new QWidget;
        auto *layout = new QVBoxLayout(central);

        auto *archiveRow = new QHBoxLayout;
        archiveEdit_ = new QLineEdit;
        auto *browseArchive = new QPushButton("Choose archive…");
        archiveRow->addWidget(new QLabel("Archive:"));
        archiveRow->addWidget(archiveEdit_, 1);
        archiveRow->addWidget(browseArchive);
        layout->addLayout(archiveRow);

        auto *details = new QGroupBox("Application details");
        auto *form = new QFormLayout(details);
        nameEdit_ = new QLineEdit;
        idEdit_ = new QLineEdit;
        categoriesEdit_ = new QLineEdit("Development;Utility;");
        form->addRow("Name:", nameEdit_);
        form->addRow("App ID:", idEdit_);
        form->addRow("Categories:", categoriesEdit_);
        layout->addWidget(details);

        auto *choices = new QHBoxLayout;

        auto *execBox = new QGroupBox("Executable");
        auto *execLayout = new QVBoxLayout(execBox);
        execList_ = new QListWidget;
        auto *manualExec = new QPushButton("Choose manually…");
        execLayout->addWidget(execList_);
        execLayout->addWidget(manualExec);
        choices->addWidget(execBox, 1);

        auto *iconBox = new QGroupBox("Icon");
        auto *iconLayout = new QVBoxLayout(iconBox);
        iconList_ = new QListWidget;
        iconList_->setIconSize(QSize(48, 48));
        iconPreview_ = new QLabel("No icon selected");
        iconPreview_->setAlignment(Qt::AlignCenter);
        iconPreview_->setMinimumHeight(180);
        iconPreview_->setStyleSheet("QLabel { border: 1px solid palette(mid); }");
        auto *manualIcon = new QPushButton("Choose manually…");
        auto *noIcon = new QPushButton("Use no icon");
        iconLayout->addWidget(iconList_, 1);
        iconLayout->addWidget(iconPreview_);
        iconLayout->addWidget(manualIcon);
        iconLayout->addWidget(noIcon);
        choices->addWidget(iconBox, 1);

        layout->addLayout(choices, 1);

        auto *scopeBox = new QGroupBox("Install scope");
        auto *scopeLayout = new QVBoxLayout(scopeBox);
        currentUser_ = new QRadioButton("Current user — no administrator prompt");
        systemWide_ = new QRadioButton("All users — installs under /opt using pkexec");
        currentUser_->setChecked(true);
        scopeLayout->addWidget(currentUser_);
        scopeLayout->addWidget(systemWide_);
        layout->addWidget(scopeBox);

        pathLabel_ = new QLabel;
        pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(pathLabel_);

        auto *buttons = new QHBoxLayout;
        buttons->addStretch();
        auto *installButton = new QPushButton("Install");
        auto *cancelButton = new QPushButton("Cancel");
        buttons->addWidget(cancelButton);
        buttons->addWidget(installButton);
        layout->addLayout(buttons);

        setCentralWidget(central);

        connect(browseArchive, &QPushButton::clicked, this, [this] { chooseArchive(); });
        connect(archiveEdit_, &QLineEdit::editingFinished, this, [this] { loadArchive(archiveEdit_->text()); });
        connect(idEdit_, &QLineEdit::textChanged, this, [this] { updatePaths(); });
        connect(currentUser_, &QRadioButton::toggled, this, [this] { updatePaths(); });
        connect(execList_, &QListWidget::itemSelectionChanged, this, [this] { selectedExec_ = selectedData(execList_); });
        connect(iconList_, &QListWidget::itemSelectionChanged, this, [this] {
            selectedIcon_ = selectedData(iconList_);
            updateIconPreview();
        });
        connect(manualExec, &QPushButton::clicked, this, [this] { chooseManualExecutable(); });
        connect(manualIcon, &QPushButton::clicked, this, [this] { chooseManualIcon(); });
        connect(noIcon, &QPushButton::clicked, this, [this] {
            selectedIcon_.clear();
            iconList_->clearSelection();
            updateIconPreview();
        });
        connect(installButton, &QPushButton::clicked, this, [this] { install(); });
        connect(cancelButton, &QPushButton::clicked, this, &QWidget::close);

        if (!archivePath.isEmpty()) {
            archiveEdit_->setText(archivePath);
            loadArchive(archivePath);
        }
    }

private:
    QString selectedData(QListWidget *list) const
    {
        const auto items = list->selectedItems();
        return items.isEmpty() ? QString() : items.first()->data(Qt::UserRole).toString();
    }

    void chooseArchive()
    {
        const QString path = QFileDialog::getOpenFileName(this, "Choose application archive", QDir::homePath(),
            "Archives (*.tar.gz *.tgz *.tar.xz *.txz *.tar.zst *.tar.bz2 *.tar *.zip);;All files (*)");
        if (!path.isEmpty()) {
            archiveEdit_->setText(path);
            loadArchive(path);
        }
    }

    void loadArchive(const QString &archive)
    {
        if (archive.isEmpty() || !QFileInfo::exists(archive)) return;

        tempDir_ = std::make_unique<QTemporaryDir>();
        if (!tempDir_->isValid()) {
            QMessageBox::critical(this, "Extraction failed", "Could not create temporary directory.");
            return;
        }

        QStringList args;
        const QString program = extractionProgram(archive, &args);
        if (program == "unzip") args << "-d" << tempDir_->path();
        else args << "-C" << tempDir_->path();

        QString error;
        if (!runProcess(program, args, &error)) {
            QMessageBox::critical(this, "Extraction failed", error);
            tempDir_.reset();
            return;
        }

        root_ = commonRoot(tempDir_->path());
        const QString archiveName = QFileInfo(archive).fileName();
        const QString id = slugify(archiveName);
        idEdit_->setText(id);
        nameEdit_->setText(titleFromSlug(id));

        populateExecutables(executableCandidates(root_, id));
        populateIcons(iconCandidates(root_, id));
        updatePaths();
    }

    void populateExecutables(const QList<Candidate> &candidates)
    {
        execList_->clear();
        selectedExec_.clear();
        for (const Candidate &candidate : candidates) {
            auto *item = new QListWidgetItem(QString("%1  (score %2)").arg(candidate.relativePath).arg(candidate.score));
            item->setData(Qt::UserRole, candidate.relativePath);
            execList_->addItem(item);
        }
        if (execList_->count() > 0) {
            execList_->setCurrentRow(0);
            selectedExec_ = execList_->item(0)->data(Qt::UserRole).toString();
        }
    }

    void populateIcons(const QList<Candidate> &candidates)
    {
        iconList_->clear();
        selectedIcon_.clear();
        for (const Candidate &candidate : candidates) {
            const QString absolute = QDir(root_).filePath(candidate.relativePath);
            auto *item = new QListWidgetItem(QIcon(absolute), QString("%1  (score %2)").arg(candidate.relativePath).arg(candidate.score));
            item->setData(Qt::UserRole, candidate.relativePath);
            iconList_->addItem(item);
        }
        if (iconList_->count() > 0) {
            iconList_->setCurrentRow(0);
            selectedIcon_ = iconList_->item(0)->data(Qt::UserRole).toString();
        }
        updateIconPreview();
    }

    void chooseManualExecutable()
    {
        if (root_.isEmpty()) return;
        const QString path = QFileDialog::getOpenFileName(this, "Choose executable", root_);
        if (path.isEmpty()) return;
        selectedExec_ = QDir(root_).relativeFilePath(path);
        auto *item = new QListWidgetItem(selectedExec_ + "  (manual)");
        item->setData(Qt::UserRole, selectedExec_);
        execList_->insertItem(0, item);
        execList_->setCurrentItem(item);
    }

    void chooseManualIcon()
    {
        if (root_.isEmpty()) return;
        const QString path = QFileDialog::getOpenFileName(this, "Choose icon", root_, "Images (*.png *.svg *.xpm *.jpg *.jpeg);;All files (*)");
        if (path.isEmpty()) return;
        selectedIcon_ = QDir(root_).relativeFilePath(path);
        auto *item = new QListWidgetItem(QIcon(path), selectedIcon_ + "  (manual)");
        item->setData(Qt::UserRole, selectedIcon_);
        iconList_->insertItem(0, item);
        iconList_->setCurrentItem(item);
        updateIconPreview();
    }

    void updateIconPreview()
    {
        if (selectedIcon_.isEmpty() || root_.isEmpty()) {
            iconPreview_->setPixmap({});
            iconPreview_->setText("No icon selected");
            return;
        }
        QPixmap pixmap(QDir(root_).filePath(selectedIcon_));
        if (pixmap.isNull()) {
            iconPreview_->setPixmap({});
            iconPreview_->setText(selectedIcon_);
            return;
        }
        iconPreview_->setText({});
        iconPreview_->setPixmap(pixmap.scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }

    void updatePaths()
    {
        const QString id = slugify(idEdit_->text());
        if (currentUser_->isChecked()) {
            pathLabel_->setText(QString("Install directory: %1/.local/opt/%2\nLauncher: %1/.local/bin/%2\nDesktop entry: %1/.local/share/applications/%2.desktop")
                .arg(QDir::homePath(), id));
        } else {
            pathLabel_->setText(QString("Install directory: /opt/%1\nLauncher: /usr/local/bin/%1\nDesktop entry: /usr/local/share/applications/%1.desktop").arg(id));
        }
    }

    void install()
    {
        if (root_.isEmpty()) {
            QMessageBox::warning(this, "Nothing to install", "Choose and extract an archive first.");
            return;
        }
        const QString name = nameEdit_->text().trimmed();
        const QString id = slugify(idEdit_->text());
        if (name.isEmpty() || id.isEmpty() || selectedExec_.isEmpty()) {
            QMessageBox::warning(this, "Missing fields", "Name, app ID, and executable are required.");
            return;
        }
        const QString sourceExec = QDir(root_).filePath(selectedExec_);
        if (!QFileInfo::exists(sourceExec)) {
            QMessageBox::warning(this, "Invalid executable", "Selected executable does not exist.");
            return;
        }

        if (currentUser_->isChecked()) installCurrentUser(name, id);
        else installSystemWide(name, id);
    }

    void installCurrentUser(const QString &name, const QString &id)
    {
        const QString installDir = QDir(QDir::homePath()).filePath(".local/opt/" + id);
        const QString launcher = QDir(QDir::homePath()).filePath(".local/bin/" + id);
        const QString desktop = QDir(QDir::homePath()).filePath(".local/share/applications/" + id + ".desktop");

        if (QFileInfo::exists(installDir)) {
            const auto answer = QMessageBox::question(this, "Replace existing installation", installDir + " already exists. Replace it?");
            if (answer != QMessageBox::Yes) return;
            QDir(installDir).removeRecursively();
        }

        QString error;
        if (!copyRecursively(root_, installDir, &error)) {
            QMessageBox::critical(this, "Installation failed", error);
            return;
        }

        QDir().mkpath(QFileInfo(launcher).absolutePath());
        QFile::remove(launcher);
        if (!QFile::link(QDir(installDir).filePath(selectedExec_), launcher)) {
            QMessageBox::critical(this, "Installation failed", "Could not create launcher symlink: " + launcher);
            return;
        }

        const QString icon = selectedIcon_.isEmpty() ? QString() : QDir(installDir).filePath(selectedIcon_);
        QDir().mkpath(QFileInfo(desktop).absolutePath());
        QSaveFile file(desktop);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::critical(this, "Installation failed", file.errorString());
            return;
        }
        file.write(desktopEntry(name, launcher, icon, categoriesEdit_->text()).toUtf8());
        if (!file.commit()) {
            QMessageBox::critical(this, "Installation failed", file.errorString());
            return;
        }

        QMessageBox::information(this, "Installed", QString("%1 installed successfully.\n\nLauncher: %2").arg(name, launcher));
    }

    void installSystemWide(const QString &name, const QString &id)
    {
        const QString installDir = "/opt/" + id;
        const QString launcher = "/usr/local/bin/" + id;
        const QString desktop = "/usr/local/share/applications/" + id + ".desktop";
        const QString icon = selectedIcon_.isEmpty() ? QString() : QDir(installDir).filePath(selectedIcon_);

        QTemporaryDir commandDir;
        if (!commandDir.isValid()) {
            QMessageBox::critical(this, "Installation failed", "Could not create temporary helper directory.");
            return;
        }
        const QString desktopTemp = QDir(commandDir.path()).filePath(id + ".desktop");
        QFile desktopFile(desktopTemp);
        if (!desktopFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::critical(this, "Installation failed", desktopFile.errorString());
            return;
        }
        desktopFile.write(desktopEntry(name, launcher, icon, categoriesEdit_->text()).toUtf8());
        desktopFile.close();

        const QString script = QString(
            "set -eu\n"
            "rm -rf %1\n"
            "mkdir -p %1 /usr/local/bin /usr/local/share/applications\n"
            "cp -a %2/. %1/\n"
            "chmod +x %3\n"
            "ln -sfn %3 %4\n"
            "cp %5 %6\n"
        ).arg(shellQuote(installDir), shellQuote(root_), shellQuote(QDir(installDir).filePath(selectedExec_)),
              shellQuote(launcher), shellQuote(desktopTemp), shellQuote(desktop));

        QString error;
        if (!runProcess("pkexec", {"/bin/sh", "-c", script}, &error)) {
            QMessageBox::critical(this, "Installation failed", error);
            return;
        }
        QMessageBox::information(this, "Installed", QString("%1 installed successfully for all users.\n\nLauncher: %2").arg(name, launcher));
    }

    QLineEdit *archiveEdit_ = nullptr;
    QLineEdit *nameEdit_ = nullptr;
    QLineEdit *idEdit_ = nullptr;
    QLineEdit *categoriesEdit_ = nullptr;
    QListWidget *execList_ = nullptr;
    QListWidget *iconList_ = nullptr;
    QLabel *iconPreview_ = nullptr;
    QLabel *pathLabel_ = nullptr;
    QRadioButton *currentUser_ = nullptr;
    QRadioButton *systemWide_ = nullptr;

    std::unique_ptr<QTemporaryDir> tempDir_;
    QString root_;
    QString selectedExec_;
    QString selectedIcon_;
};

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("appinstall");
    QApplication::setOrganizationName("appinstall");

    QString archive;
    if (argc > 1) archive = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();

    MainWindow window(archive);
    window.show();
    return app.exec();
}
