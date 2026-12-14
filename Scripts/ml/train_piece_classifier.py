#!/usr/bin/env python3
"""Trains the 13-class square classifier for photos of physical boards and exports it to
Core ML. NOT RUN in this delivery: it needs a labelled photo dataset, which does not exist
yet (see Documentation/ML_PIPELINE.md for the dataset format and collection procedure).

Dataset layout (one directory per photo session):
  <root>/<session>/<name>.jpg
  <root>/<session>/<name>.json  {"corners": [[x,y] a8, h8, h1, a1], "fen": "<placement or full FEN>",
                                 "license": "...", "source": "..."}
Squares are cut from the rectified board with a margin that includes the piece's top
(pieces extend above their square in perspective). Classes: empty + 12 pieces.

Usage:
  pip install torch torchvision pillow numpy coremltools
  train_piece_classifier.py --data <root> --out <dir> [--epochs 30] [--seed 1]
Outputs: <out>/PieceClassifier.mlpackage, <out>/model_card.json (metrics on the held-out
sessions, dataset hash, class list, input size). Splits are by session so the same board
and lighting never appear in both training and validation.
"""
import argparse, hashlib, json, pathlib, random, sys

CLASSES = [".", "P", "N", "B", "R", "Q", "K", "p", "n", "b", "r", "q", "k"]
INPUT = 64          # square crop size fed to the network
LIFT = 0.6          # extra crop height above each square, fraction of a square


def placement_from_fen(fen):
    rows = fen.split()[0].split("/")
    out = ["."] * 64
    for r, row in enumerate(rows):
        f = 0
        for c in row:
            if c.isdigit():
                f += int(c)
            else:
                out[(7 - r) * 8 + f] = c
                f += 1
    return out


def homography(src, dst):
    import numpy as np
    a = []
    for (x, y), (u, v) in zip(src, dst):
        a.append([x, y, 1, 0, 0, 0, -u * x, -u * y, -u])
        a.append([0, 0, 0, x, y, 1, -v * x, -v * y, -v])
    _, _, vt = np.linalg.svd(np.array(a, dtype=float))
    h = vt[-1].reshape(3, 3)
    return h / h[2, 2]


def square_crops(image, corners, size=8 * 96):
    """Rectifies the board (with headroom above rank 8) and returns 64 crops, index = square."""
    import numpy as np
    from PIL import Image
    s = size / 8
    lift = s * LIFT
    dst = [(0, lift), (size, lift), (size, size + lift), (0, size + lift)]
    h = homography(dst, corners)  # output pixel -> image pixel
    coeffs = (h / h[2, 2]).flatten()[:8]
    rect = image.transform((size, int(size + lift)), Image.PERSPECTIVE, tuple(coeffs), Image.BILINEAR)
    crops = [None] * 64
    for row in range(8):
        for col in range(8):
            sq = (7 - row) * 8 + col
            box = (int(col * s), int(row * s), int((col + 1) * s), int((row + 1) * s + lift))
            crops[sq] = rect.crop(box).resize((INPUT, INPUT))
    return crops


def load_dataset(root):
    from PIL import Image
    sessions = {}
    digest = hashlib.sha256()
    for meta in sorted(pathlib.Path(root).glob("*/*.json")):
        img_path = meta.with_suffix(".jpg")
        if not img_path.exists():
            continue
        info = json.loads(meta.read_text())
        digest.update(meta.read_bytes())
        image = Image.open(img_path).convert("RGB")
        labels = placement_from_fen(info["fen"])
        crops = square_crops(image, [tuple(p) for p in info["corners"]])
        sessions.setdefault(meta.parent.name, []).extend(zip(crops, [CLASSES.index(c) for c in labels]))
    return sessions, digest.hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--epochs", type=int, default=30)
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args()

    import numpy as np
    import torch
    import torch.nn as nn
    import torchvision.transforms as T

    random.seed(a.seed)
    torch.manual_seed(a.seed)
    sessions, data_hash = load_dataset(a.data)
    if len(sessions) < 3:
        sys.exit("Need at least 3 photo sessions (boards/lighting set-ups) to hold some out for validation.")
    names = sorted(sessions)
    random.shuffle(names)
    held_out = set(names[: max(1, len(names) // 5)])
    train = [x for n in names if n not in held_out for x in sessions[n]]
    val = [x for n in held_out for x in sessions[n]]

    augment = T.Compose([T.ColorJitter(0.4, 0.4, 0.3, 0.05), T.RandomAffine(6, translate=(0.06, 0.06), scale=(0.9, 1.1)),
                         T.GaussianBlur(3, (0.1, 1.2)), T.ToTensor()])
    plain = T.ToTensor()

    class Data(torch.utils.data.Dataset):
        def __init__(self, items, tf):
            self.items, self.tf = items, tf
        def __len__(self):
            return len(self.items)
        def __getitem__(self, i):
            img, y = self.items[i]
            return self.tf(img), y

    def block(i, o):
        return nn.Sequential(nn.Conv2d(i, o, 3, padding=1), nn.BatchNorm2d(o), nn.ReLU(), nn.MaxPool2d(2))

    model = nn.Sequential(block(3, 32), block(32, 64), block(64, 128), block(128, 128), nn.Flatten(),
                          nn.Dropout(0.3), nn.Linear(128 * 4 * 4, 128), nn.ReLU(), nn.Linear(128, len(CLASSES)))
    # Empty squares dominate; weight classes by inverse frequency.
    counts = np.bincount([y for _, y in train], minlength=len(CLASSES)) + 1
    weights = torch.tensor((counts.sum() / counts) / (counts.sum() / counts).mean(), dtype=torch.float32)
    loss_fn = nn.CrossEntropyLoss(weight=weights)
    opt = torch.optim.AdamW(model.parameters(), lr=2e-3, weight_decay=1e-4)
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, a.epochs)
    tl = torch.utils.data.DataLoader(Data(train, augment), batch_size=128, shuffle=True)
    vl = torch.utils.data.DataLoader(Data(val, plain), batch_size=256)

    def evaluate():
        model.eval()
        correct = total = 0
        confusion = np.zeros((len(CLASSES), len(CLASSES)), dtype=int)
        with torch.no_grad():
            for x, y in vl:
                p = model(x).argmax(1)
                for t, q in zip(y.tolist(), p.tolist()):
                    confusion[t, q] += 1
                correct += (p == y).sum().item()
                total += len(y)
        return correct / max(1, total), confusion

    for epoch in range(a.epochs):
        model.train()
        for x, y in tl:
            opt.zero_grad()
            loss_fn(model(x), y).backward()
            opt.step()
        sched.step()
        acc, _ = evaluate()
        print(f"epoch {epoch + 1}: held-out square accuracy {acc:.4f}")

    acc, confusion = evaluate()
    # Full-board accuracy on held-out photos (every square right).
    boards_ok = boards = 0
    for n in held_out:
        items = sessions[n]
        for start in range(0, len(items), 64):
            chunk = items[start:start + 64]
            with torch.no_grad():
                pred = model(torch.stack([plain(img) for img, _ in chunk])).argmax(1).tolist()
            boards += 1
            boards_ok += all(p == y for p, (_, y) in zip(pred, chunk))

    out = pathlib.Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    import coremltools as ct
    model.eval()
    traced = torch.jit.trace(model, torch.rand(1, 3, INPUT, INPUT))
    mlmodel = ct.convert(traced, inputs=[ct.ImageType(name="square", shape=(1, 3, INPUT, INPUT), scale=1 / 255.0)],
                         classifier_config=ct.ClassifierConfig(CLASSES), minimum_deployment_target=ct.target.iOS17)
    mlmodel.short_description = "13-class chess square classifier (empty + 12 pieces)"
    mlmodel.save(str(out / "PieceClassifier.mlpackage"))
    card = {"classes": CLASSES, "input": INPUT, "lift": LIFT, "seed": a.seed, "dataset_sha256": data_hash,
            "train_squares": len(train), "heldout_sessions": sorted(held_out), "heldout_square_accuracy": acc,
            "heldout_full_board_accuracy": boards_ok / max(1, boards), "confusion": confusion.tolist()}
    (out / "model_card.json").write_text(json.dumps(card, indent=2))
    print(json.dumps({k: v for k, v in card.items() if k != "confusion"}, indent=2))


if __name__ == "__main__":
    main()
