// OpenLightshot - Google Drive Koprusu (Google Apps Script)
// 1. https://script.google.com adresine gidin ve "Yeni proje" olusturun.
// 2. Bu kodun tamamini yapistirin (varsa eski kodu silin).
// 3. Isterseniz SECRET_TOKEN degerini doldurun (bos birakabilirsiniz).
// 4. Sag ustten "Dagitim -> Yeni dagitim" (Deploy -> New deployment) secin.
//    - Tur: Web uygulamasi (Web app)
//    - Yurutme sekli: Ben (Me)
//    - Erisimi olanlar: Herkes (Anyone)
// 5. Verilen /exec URL'sini OpenLightshot -> Secenekler -> Google Drive -> Yontem 2'ye yapistirin.

const SECRET_TOKEN = "";

function jsonOut(obj) {
  return ContentService
    .createTextOutput(JSON.stringify(obj))
    .setMimeType(ContentService.MimeType.JSON);
}

function doGet() {
  return jsonOut({ ok: true, service: "OpenLightshot Google Apps Script Bridge" });
}

function doPost(e) {
  try {
    const req = JSON.parse(e.postData.contents || "{}");
    if (SECRET_TOKEN && req.token !== SECRET_TOKEN) {
      return jsonOut({ ok: false, error: "Gecersiz guvenlik anahtari (token)." });
    }
    if (!req.imageBase64) {
      return jsonOut({ ok: false, error: "Gorsel verisi eksik." });
    }

    const folderName = req.folderName || "OpenLightshot";
    const fileName = req.fileName || ("Screenshot_" + Date.now() + ".png");
    const makePublic = (req.shareMode !== "private");
    const linkMode = req.linkMode || "view";

    const folders = DriveApp.getFoldersByName(folderName);
    const folder = folders.hasNext() ? folders.next() : DriveApp.createFolder(folderName);

    const bytes = Utilities.base64Decode(req.imageBase64);
    const blob = Utilities.newBlob(bytes, "image/png", fileName);
    const file = folder.createFile(blob);

    if (makePublic) {
      file.setSharing(DriveApp.Access.ANYONE_WITH_LINK, DriveApp.Permission.VIEW);
    } else {
      file.setSharing(DriveApp.Access.PRIVATE, DriveApp.Permission.NONE);
    }

    const fileId = file.getId();
    const viewUrl = "https://drive.google.com/file/d/" + fileId + "/view?usp=sharing";
    const publicUrl = (makePublic && linkMode === "direct")
      ? ("https://lh3.googleusercontent.com/d/" + fileId)
      : viewUrl;

    return jsonOut({
      ok: true,
      id: fileId,
      name: file.getName(),
      isPublic: makePublic,
      viewUrl: viewUrl,
      publicUrl: publicUrl
    });
  } catch (err) {
    return jsonOut({ ok: false, error: String(err) });
  }
}
