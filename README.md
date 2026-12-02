# iOS project archive

呢個倉庫保存 ziyi 專案可公開嘅圖像、顯示、相機、感測器同電池邏輯源碼及測試。原始碼按工作目錄嘅相對路徑放喺 `ports/ziyi-hakios/`。

## 還原下載資源

[下載清單](recovery/downloads.json) 記錄檔案原路徑、上游網址、長度同 SHA-256。Apple 系統映像共用一個 IPSW 下載檔。將 IPSW 當 ZIP 開啟，按 `archive_member` 解出指定檔案，再按 `path` 放回，便可以核對 SHA-256。

[上游版本](recovery/upstreams.json) 記錄公開相依專案嘅 Git 倉庫、commit 同 tree。要取得相同版本，可以複製該倉庫並切換到指定 commit。

六個公開相依專案亦有保留上游授權聲明嘅原始碼封存。每個封存嘅下載網址同 SHA-256 都列喺上游版本清單。[下載原始碼封存](https://github.com/jin-wind/ios-workspace-20261202/releases/tag/public-dependencies-20261202)
